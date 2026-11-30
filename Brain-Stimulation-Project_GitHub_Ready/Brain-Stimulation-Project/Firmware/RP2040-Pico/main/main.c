#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "dds_bus.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG="DDS_CONFIG";
static uint8_t own_addr_type;
static uint16_t conn_handle=BLE_HS_CONN_HANDLE_NONE, tx_handle;
static bool notify_enabled, bus_ready;
static QueueHandle_t cmd_queue;
static uint8_t sim_active_mask;
static volatile bool ble_link_connected;
typedef struct { char text[96]; } cmd_msg_t;

static const ble_uuid128_t svc_uuid=BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x01,0x00,0x40,0x6e);
static const ble_uuid128_t rx_uuid=BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x02,0x00,0x40,0x6e);
static const ble_uuid128_t tx_uuid=BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x03,0x00,0x40,0x6e);

static void reply(const char *msg) {
    ESP_LOGI(TAG,"%s",msg);
    if(!notify_enabled || conn_handle==BLE_HS_CONN_HANDLE_NONE) return;
    struct os_mbuf *om=ble_hs_mbuf_from_flat(msg,strlen(msg));
    if(om) ble_gatts_notify_custom(conn_handle,tx_handle,om);
}
static void process_one(char *command) {
    char line[120];
    if(strcmp(command,"PING")==0 || strcmp(command,"DDS PING")==0) {
        reply("PONG CONFIG_ONLY"); return;
    }
    if(strcmp(command,"DDS SCAN")==0) {
        if(!bus_ready) {reply("ERR I2C_BUS_DOWN"); return;}
        for(int i=0;i<DDS_CHANNELS;i++) {
            dds_refresh(i);
            snprintf(line,sizeof(line),"CH%d 0x%02X %s",i+1,DDS_BASE_ADDRESS+i,
                    dds_present(i)?"FOUND":"MISSING"); reply(line);
        }
        return;
    }
    if(strncmp(command,"DDS ",4)!=0) {reply("ERR EXPECT DDS <0-3> COMMAND");return;}
    char *p=command+4;
    if(strcmp(p,"ALL STATUS")==0) {
        for(int i=0;i<DDS_CHANNELS;i++) {
            snprintf(line,sizeof(line),"DDS %d STATUS",i);
            process_one(line);
        }
        return;
    }
    if(p[0]<'0'||p[0]>'3'||p[1]!=' ') {reply("ERR CHANNEL 0..3");return;}
    int ch=p[0]-'0'; p+=2;
    if(!bus_ready || !dds_present(ch)) {reply("ERR PICO_NOT_PRESENT; use DDS SCAN");return;}
    esp_err_t rc=ESP_ERR_INVALID_ARG;
    bool changing_sim = false, sim_wanted = false;
    if(strcmp(p,"STATUS")==0) {
        dds_status_t st={0}; rc=dds_read_status(ch,&st);
        if(rc==ESP_OK) {
            snprintf(line,sizeof(line),"S%d FREQ=%.3f WAVE=%u AMP=%.3f EN=%u FAULT=%u",
                     ch,st.frequency_mHz/1000.0,(unsigned)st.waveform,
                     st.amplitude_uA/1000.0,(unsigned)st.enabled,(unsigned)st.fault);
            reply(line);return;
        }
    } else if(strncmp(p,"FREQ ",5)==0) {
        char *end; double hz=strtod(p+5,&end);
        if(end==p+5 || *end || !isfinite(hz) || hz<0.5 || hz>30000.0) {
            reply("ERR FREQ must be 0.5..30000 Hz");return;
        }
        uint32_t mhz=(uint32_t)llround(hz*1000.0);
        rc=dds_set_frequency(ch,mhz);
    } else if(strncmp(p,"AMP ",4)==0) {
        char *end; double ma=strtod(p+4,&end);
        if(end==p+4 || *end || !isfinite(ma) || ma<0.0 || ma>5.0) {
            reply("ERR AMP must be 0..5 mA (requested, not verified)");return;
        }
        uint16_t ua=(uint16_t)lround(ma*1000.0);
        rc=dds_set_amplitude(ch,ua);
    } else if(strncmp(p,"WAVE ",5)==0) {
        dds_wave_t wave;
        if(strcmp(p+5,"SINE")==0) wave=DDS_SINE;
        else if(strcmp(p+5,"SQUARE")==0) wave=DDS_SQUARE;
        else if(strcmp(p+5,"TRIANGLE")==0) wave=DDS_TRIANGLE;
        else {reply("ERR WAVE SINE|SQUARE|TRIANGLE");return;}
        rc=dds_set_waveform(ch,wave);
    } else if(strcmp(p,"SIM ON")==0) {
        changing_sim = true; sim_wanted = true;
        rc=dds_set_sim_enable(ch,true);
    } else if(strcmp(p,"SIM OFF")==0) {
        changing_sim = true; sim_wanted = false;
        rc=dds_set_sim_enable(ch,false);
    } else if(strcmp(p,"ON")==0 || strcmp(p,"OFF")==0 ||
              strncmp(p,"ENABLE",6)==0 || strncmp(p,"SET_ALL",7)==0) {
        reply("ERR OUTPUT_LOCKED: no activation command");return;
    } else {reply("ERR COMMAND FREQ|AMP|WAVE|STATUS|SIM ON|SIM OFF");return;}
    if(rc!=ESP_OK) {
        snprintf(line,sizeof(line),"ERR S%d %s (output must be OFF; status must be valid)",
                 ch,esp_err_to_name(rc)); reply(line);
    } else {
        if (changing_sim) {
            if (sim_wanted) sim_active_mask |= (uint8_t)(1u << ch);
            else sim_active_mask &= (uint8_t)~(1u << ch);
        }
        snprintf(line,sizeof(line),"OK S%d CONFIG/SIM UPDATED (DAC OUTPUT LOCKED)",ch);
        reply(line);
    }
}
static void command_task(void *ctx) {
    (void)ctx;
    cmd_msg_t msg;
    TickType_t next_heartbeat = xTaskGetTickCount() + pdMS_TO_TICKS(250);
    for (;;) {
        if (xQueueReceive(cmd_queue, &msg, pdMS_TO_TICKS(50)) == pdTRUE) {
            /* Drop queued commands if the browser has disconnected. */
            if (ble_link_connected) process_one(msg.text);
        }
        if (!ble_link_connected && sim_active_mask) {
            /* Best effort STOP, followed by Pico's independent 1s timeout. */
            for (int ch = 0; ch < DDS_CHANNELS; ++ch) {
                if (sim_active_mask & (1u << ch)) dds_set_sim_enable(ch, false);
            }
            sim_active_mask = 0;
        }
        if ((int32_t)(xTaskGetTickCount() - next_heartbeat) >= 0) {
            next_heartbeat = xTaskGetTickCount() + pdMS_TO_TICKS(250);
            if (ble_link_connected) {
                for (int ch = 0; ch < DDS_CHANNELS; ++ch) {
                    if ((sim_active_mask & (1u << ch)) &&
                        dds_send_sim_heartbeat(ch) != ESP_OK) {
                        /* Stop requesting keepalives if slave disappeared;
                         * its 1-second timeout will clear simulated enable. */
                        sim_active_mask &= (uint8_t)~(1u << ch);
                        reply("ERR SIM HEARTBEAT_FAILED; SIM DISABLED BY PICO TIMEOUT");
                    }
                }
            }
        }
    }
}
static int nus_access(uint16_t conn,uint16_t attr,struct ble_gatt_access_ctxt *ctxt,void *arg) {
    (void)conn;(void)attr;(void)arg;
    if(ctxt->op==BLE_GATT_ACCESS_OP_READ_CHR) {
        const char *s="BrainStim config-only; output locked";
        return os_mbuf_append(ctxt->om,s,strlen(s))==0?0:BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if(ctxt->op==BLE_GATT_ACCESS_OP_WRITE_CHR) {
        cmd_msg_t msg={0}; size_t n=OS_MBUF_PKTLEN(ctxt->om);
        if(n==0 || n>=sizeof(msg.text)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        if(ble_hs_mbuf_to_flat(ctxt->om,msg.text,n,NULL)!=0) return BLE_ATT_ERR_UNLIKELY;
        msg.text[n]='\0';
        while(n && isspace((unsigned char)msg.text[n-1])) msg.text[--n]='\0';
        if(!cmd_queue || xQueueSend(cmd_queue,&msg,0)!=pdTRUE) return BLE_ATT_ERR_INSUFFICIENT_RES;
        return 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}
static const struct ble_gatt_svc_def services[]={
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&svc_uuid.u,
     .characteristics=(struct ble_gatt_chr_def[]){
       {.uuid=&tx_uuid.u,.access_cb=nus_access,.val_handle=&tx_handle,
        .flags=BLE_GATT_CHR_F_READ|BLE_GATT_CHR_F_NOTIFY},
       {.uuid=&rx_uuid.u,.access_cb=nus_access,
        .flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_NO_RSP},
       {0}}}, {0}
};
static void advertise(void);
static int gap_cb(struct ble_gap_event *event,void *arg) {
    (void)arg;
    switch(event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if(event->connect.status==0) {
                conn_handle=event->connect.conn_handle;notify_enabled=false;ble_link_connected=true;
            } else advertise();break;
        case BLE_GAP_EVENT_DISCONNECT:
            conn_handle=BLE_HS_CONN_HANDLE_NONE;notify_enabled=false;ble_link_connected=false;advertise();break;
        case BLE_GAP_EVENT_ADV_COMPLETE:advertise();break;
        case BLE_GAP_EVENT_SUBSCRIBE:
            if(event->subscribe.attr_handle==tx_handle) notify_enabled=event->subscribe.cur_notify;
            break;
        default:break;
    }
    return 0;
}
static void advertise(void) {
    struct ble_hs_adv_fields f={0};
    f.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
    /* 128-bit service UUID + flags fit in the 31-byte legacy advertising PDU.
     * Put the full device name in the separate scan response PDU. */
    f.uuids128=&svc_uuid; f.num_uuids128=1; f.uuids128_is_complete=1;
    int rc=ble_gap_adv_set_fields(&f);
    if(rc!=0) { ESP_LOGE(TAG,"Advertising fields error %d",rc); return; }
    struct ble_hs_adv_fields scan_rsp={0};
    scan_rsp.name=(const uint8_t*)"BS2-CONFIG";
    scan_rsp.name_len=strlen("BS2-CONFIG");
    scan_rsp.name_is_complete=1;
    rc=ble_gap_adv_rsp_set_fields(&scan_rsp);
    if(rc!=0) { ESP_LOGE(TAG,"Scan response error %d",rc); return; }
    struct ble_gap_adv_params p={0};
    p.conn_mode=BLE_GAP_CONN_MODE_UND;p.disc_mode=BLE_GAP_DISC_MODE_GEN;
    ble_gap_adv_start(own_addr_type,NULL,BLE_HS_FOREVER,&p,gap_cb,NULL);
}
static void on_sync(void) {
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0,&own_addr_type);
    advertise();
}
static void host_task(void *arg) {(void)arg;nimble_port_run();nimble_port_freertos_deinit();}
void app_main(void) {
    ESP_LOGW(TAG,"CONFIG-ONLY: DISCONNECT HIGH-VOLTAGE POWER; DO NOT ATTACH ELECTRODES");
    esp_err_t rc=nvs_flash_init();
    if(rc==ESP_ERR_NVS_NO_FREE_PAGES || rc==ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());rc=nvs_flash_init();
    }
    ESP_ERROR_CHECK(rc);
    rc=dds_bus_init();bus_ready=(rc==ESP_OK);
    if(!bus_ready) ESP_LOGE(TAG,"I2C bus init failed: %s",esp_err_to_name(rc));
    cmd_queue=xQueueCreate(12,sizeof(cmd_msg_t));
    configASSERT(cmd_queue!=NULL);
    xTaskCreate(command_task,"dds_commands",4096,NULL,5,NULL);
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb=on_sync;
    ble_svc_gap_init();ble_svc_gatt_init();
    ESP_ERROR_CHECK(ble_gatts_count_cfg(services));
    ESP_ERROR_CHECK(ble_gatts_add_svcs(services));
    ESP_ERROR_CHECK(ble_svc_gap_device_name_set("BS2-CONFIG"));
    nimble_port_freertos_init(host_task);
}

/*
 * GHL wireless receiver: Gazell host (pairs guitar) + USB HID (presents as the
 * Guitar Hero Live dongle, VID/PID 12BA:074B) to the computer.
 *  - RF side: discovery(0x0A)+PairingD(0x0B)+DeviceAddr(0x0D), then guitar streams
 *    connected data (type 0x08) on pipe 2 (see PROTOCOL.md 11-12).
 *  - USB side: 27-byte gamepad report; maps RF controller state -> HID. Absorbs the
 *    host's ~10s keepalive (SET_REPORT).
 */
#include "nrf_gzll.h"
#include "app_timer.h"
#include "app_error.h"
#include "nrf_gzll_error.h"
#include "nrf_log.h"
#include "nrf_log_ctrl.h"
#include "nrf_log_default_backends.h"
#include "nrf_drv_clock.h"
#include "app_usbd.h"
#include "app_usbd_core.h"
#include "app_usbd_hid_generic.h"
#include "app_usbd_string_desc.h"

/* ---------- Gazell / pairing (RF side) ---------- */
#define PAIRING_BASE_ADDR   0x0B070504u
#define PAIRING_PREFIX      0x00
#define PAIRING_PIPE        0
#define DATA_PIPE           1
static uint8_t CHANNELS[]   = {2, 25, 31, 48, 79};
static const uint8_t VALID_ID[3] = {0x32, 0x53, 0x66};
static const uint8_t SYS_ADDR[4] = {0x55, 0x0A, 0x88, 0x30};
static const uint8_t DEV_ADDR[4] = {0x55, 0x66, 0x77, 0x88};
static uint8_t m_rx[NRF_GZLL_CONST_MAX_PAYLOAD_LENGTH];
static uint8_t m_ack[NRF_GZLL_CONST_MAX_PAYLOAD_LENGTH];
static uint8_t m_ack_len = 1;
static uint32_t m_rx_count, m_data_count;

/* ---------- USB HID (GHL dongle) ---------- */
#define HID_GENERIC_INTERFACE  0
#define HID_GENERIC_EPIN       NRF_DRV_USBD_EPIN1
/* IN+OUT HID interface, matching the real GHL dongle (required for PS3 recognition). */
#define HID_GENERIC_EPOUT      NRF_DRV_USBD_EPOUT1
#define HID_GENERIC_EP_COUNT   2
#define ENDPOINT_LIST() (HID_GENERIC_EPIN, HID_GENERIC_EPOUT)
#define REPORT_IN_QUEUE_SIZE   1
#define REPORT_OUT_MAXSIZE     8      /* absorb the 8-byte keepalive */
#define REPORT_FEATURE_MAXSIZE 0
#define GHL_REPORT_LEN         27


static void hid_user_ev_handler(app_usbd_class_inst_t const * p_inst,
                                app_usbd_hid_user_event_t event);
/* Byte-exact GHL PS3/Wii-U dongle HID report descriptor (expanded from Santroller's
 * TUD_HID_REPORT_DESC_PS3_THIRDPARTY_GAMEPAD). 13 buttons + hat + X/Y/Z/Rz + 12 vendor
 * pressure bytes + PS3 output/feature items + 4x u16 accel (tilt). 27-byte input report.
 * This is a real GHL guitar to the host: works on PS3 and natively in Clone Hero. */
APP_USBD_HID_GENERIC_SUBCLASS_REPORT_DESC(ghl_rep_desc,
    {0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x05, 0x09, 0x15, 0x00, 0x25, 0x01,
     0x35, 0x00, 0x45, 0x01, 0x95, 0x0D, 0x75, 0x01, 0x19, 0x01, 0x29, 0x0D,
     0x81, 0x02, 0x95, 0x03, 0x81, 0x03, 0x05, 0x01, 0x09, 0x39, 0x25, 0x07,
     0x46, 0x3B, 0x01, 0x95, 0x01, 0x75, 0x04, 0x81, 0x02, 0x95, 0x01, 0x81,
     0x03, 0x05, 0x01, 0x26, 0xFF, 0x00, 0x46, 0xFF, 0x00, 0x09, 0x30, 0x09,
     0x31, 0x09, 0x32, 0x09, 0x35, 0x95, 0x04, 0x75, 0x08, 0x81, 0x02, 0x06,
     0x00, 0xFF, 0x09, 0x20, 0x09, 0x21, 0x09, 0x22, 0x09, 0x23, 0x09, 0x24,
     0x09, 0x25, 0x09, 0x26, 0x09, 0x27, 0x09, 0x28, 0x09, 0x29, 0x09, 0x2A,
     0x09, 0x2B, 0x95, 0x0C, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x81,
     0x02, 0x75, 0x08, 0x0A, 0x21, 0x26, 0x95, 0x08, 0x91, 0x02, 0x0A, 0x21,
     0x26, 0x95, 0x20, 0xB1, 0x02, 0x09, 0x2C, 0x09, 0x2D, 0x09, 0x2E, 0x09,
     0x2F, 0x95, 0x04, 0x26, 0xFF, 0x03, 0x46, 0xFF, 0x03, 0x75, 0x10, 0x95,
     0x04, 0x81, 0x02, 0xC0});
static const app_usbd_hid_subclass_desc_t * reps[] = {&ghl_rep_desc};
APP_USBD_HID_GENERIC_GLOBAL_DEF(m_hid, HID_GENERIC_INTERFACE, hid_user_ev_handler,
                                ENDPOINT_LIST(), reps, REPORT_IN_QUEUE_SIZE,
                                REPORT_OUT_MAXSIZE, REPORT_FEATURE_MAXSIZE,
                                APP_USBD_HID_SUBCLASS_NONE, APP_USBD_HID_PROTO_GENERIC);

static uint8_t  m_report[GHL_REPORT_LEN];
static volatile bool m_rep_pending;
static volatile bool m_new_data;
static uint8_t m_data_snap[20];
static uint32_t m_sent, m_sendfail, m_done;

/* --- PS3 recognition handshake --------------------------------------------
 * The PS3 will not poll a controller until it answers GET_REPORT(FEATURE) for a
 * set of report IDs with specific "magic" bytes. Values from Santroller
 * (src/emulation/usb/ps3_device.cpp). app_usbd_hid_generic's on_get_report is
 * patched to call ghl_ps3_get_feature_report() for FEATURE. */
static uint8_t ef_byte = 0;
static const uint8_t ps3_f01[64] = {
    0x00,0x01,0x04,0x00,0x07,0x0c,0x01,0x02, 0x18,0x18,0x18,0x18,0x09,0x0a,0x10,0x11,
    0x12,0x13,0x00,0x00,0x00,0x00,0x04,0x00, 0x02,0x02,0x02,0x02,0x00,0x00,0x00,0x04,
    0x04,0x04,0x04,0x00,0x00,0x04,0x00,0x01, 0x02,0x07,0x00,0x17,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
static const uint8_t ps3_f2[64] = {
    0xf2,0xff,0xff,0x00,0x01,0x02,0x03,0x04, 0x05,0x06,0x00,0x03,0x50,0x81,0xd8,0x01,
    0x8a,0x13,0x00,0x00,0x00,0x00,0x04,0x00, 0x02,0x02,0x02,0x02,0x00,0x00,0x00,0x04,
    0x04,0x04,0x04,0x00,0x00,0x04,0x00,0x01, 0x02,0x07,0x00,0x17,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
static const uint8_t ps3_f5[64] = {
    0x01,0x00,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa, 0xff,0xf7,0x00,0x03,0x50,0x81,0xd8,0x01,
    0x8a,0x13,0x00,0x00,0x00,0x00,0x04,0x00, 0x02,0x02,0x02,0x02,0x00,0x00,0x00,0x04,
    0x04,0x04,0x04,0x00,0x00,0x04,0x00,0x01, 0x02,0x07,0x00,0x17,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
static const uint8_t ps3_f7[64] = {
    0x01,0x04,0xc4,0x02,0xd6,0x01,0xee,0xff, 0x14,0x13,0x01,0x02,0xc4,0x01,0xd6,0x00,
    0x00,0x02,0x02,0x02,0x00,0x03,0x00,0x00, 0x02,0x00,0x00,0x02,0x62,0x01,0x02,0x01,
    0x5e,0x00,0x32,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x05,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
static uint8_t ps3_f8[64] = {
    0x00,0x01,0x00,0x00,0x07,0x03,0x01,0xb0, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x02,0x6b,0x02,0x68,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x05,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
static uint8_t ps3_ef[64] = {
    0x00,0xef,0x04,0x00,0x05,0x03,0x01,0xb0, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x02,0x00,0x00,0x00,0x02,0x00,0x03, 0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x04,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};

const uint8_t * ghl_ps3_get_feature_report(uint8_t report_id, size_t * p_size)
{
    switch (report_id) {
    case 0xF2: *p_size = sizeof(ps3_f2);  return ps3_f2;
    case 0xF5: *p_size = sizeof(ps3_f5);  return ps3_f5;
    case 0xF7: *p_size = sizeof(ps3_f7);  return ps3_f7;
    case 0xF8: ps3_f8[7] = ef_byte; *p_size = sizeof(ps3_f8); return ps3_f8;
    case 0xEF: ps3_ef[7] = ef_byte; *p_size = sizeof(ps3_ef); return ps3_ef;
    case 0x01: *p_size = sizeof(ps3_f01); return ps3_f01;
    default:   *p_size = 0; return NULL;
    }
}

/* ---------- RF -> USB mapping ---------- */
static void map_controller(const uint8_t *rf, uint8_t len)
{
    /* rf: [0]=08 [1-4]=devid [5]=fret bitmask [6]=btns [7]=hat(0x0F) [8-11]=analog... */
    uint8_t r[GHL_REPORT_LEN];
    for (int i = 0; i < GHL_REPORT_LEN; i++) r[i] = 0;
    /* Byte-exact GHL dongle layout (PlasticBand/hid-sony); the console reads fixed
     * positions. Also makes Clone Hero see a real GHL guitar. */
    r[0] = (len > 5)  ? rf[5]  : 0;        /* frets bitmask (buttons 1-6) */
    r[1] = (len > 6)  ? rf[6]  : 0;        /* Select/Start/L3/PS */
    r[2] = (len > 7)  ? rf[7]  : 0x0F;     /* d-pad hat (0x0F neutral) */
    r[3] = 0x80;                           /* left stick X (unused) */
    r[4] = (len > 9)  ? rf[9]  : 0x80;     /* STRUM (left stick Y): 00 up/80/FF down */
    r[5] = 0x80;                           /* right stick X (unused) */
    r[6] = (len > 11) ? rf[11] : 0x80;     /* WHAMMY (right stick Y): 80 -> FF */
    /* bytes 7-18 pressure (unused). tilt: accel X as u16 LE at 19-20 (10-bit). */
    {
        uint16_t tilt = (uint16_t)((len > 10) ? rf[10] : 0x80) << 2; /* 0x80->0x200 ctr, 0xFF->0x3FC up */
        r[19] = tilt & 0xFF;
        r[20] = (tilt >> 8) & 0xFF;
    }
    memcpy(m_report, r, GHL_REPORT_LEN);
}

static void set_reply(const uint8_t *rx, uint32_t len)
{
    uint8_t cmd = len ? rx[0] : 0xFF;
    if (cmd == 0x00 || cmd == 0x01) {
        m_ack[0]=0x0A; m_ack[1]=SYS_ADDR[0]; m_ack[2]=SYS_ADDR[1]; m_ack[3]=SYS_ADDR[2]; m_ack[4]=SYS_ADDR[3];
        m_ack_len=5;
    } else if (cmd == 0x03) {
        m_ack[0]=0x0B; m_ack[1]=rx[4]; m_ack[2]=rx[5]; m_ack[3]=rx[6]; m_ack[4]=rx[7];
        m_ack[5]=0x32; m_ack[6]=0x53; m_ack[7]=0x66; m_ack_len=8;
    } else if (cmd == 0x06) {
        m_ack[0]=0x0D; m_ack[1]=rx[4]; m_ack[2]=rx[5]; m_ack[3]=rx[6]; m_ack[4]=rx[7];
        m_ack[5]=0x32; m_ack[6]=0x53; m_ack[7]=0x66; m_ack_len=8;
    } else if (cmd == 0x08) {   /* connected keepalive: [0x0E, 32 53 66, device-addr] */
        m_ack[0]=0x0E; m_ack[1]=0x32; m_ack[2]=0x53; m_ack[3]=0x66;
        m_ack[4]=rx[1]; m_ack[5]=rx[2]; m_ack[6]=rx[3]; m_ack[7]=rx[4]; m_ack_len=8;
    }
}

/* ---------- Gazell callbacks ---------- */
void nrf_gzll_host_rx_data_ready(uint32_t pipe, nrf_gzll_host_rx_info_t info)
{
    uint32_t len = NRF_GZLL_CONST_MAX_PAYLOAD_LENGTH;
    bool ok = nrf_gzll_fetch_packet_from_rx_fifo(pipe, m_rx, &len);
    if (ok && len > 0) set_reply(m_rx, len);
    nrf_gzll_add_packet_to_tx_fifo(pipe, m_ack, m_ack_len);
    if (ok) {
        m_rx_count++;
        if (pipe >= 2 && len >= 12 && m_rx[0] == 0x08) {   /* connected controller data */
            map_controller(m_rx, len);
            for (int i=0;i<20;i++) m_data_snap[i] = (i<(int)len)?m_rx[i]:0;
            m_new_data = true;
            m_data_count++;
        }
    }
}
void nrf_gzll_device_tx_success(uint32_t pipe, nrf_gzll_device_tx_info_t info) {}
void nrf_gzll_device_tx_failed(uint32_t pipe, nrf_gzll_device_tx_info_t info) {}
void nrf_gzll_disabled(void) {}

/* ---------- USB callbacks ---------- */
static void hid_user_ev_handler(app_usbd_class_inst_t const * p_inst,
                                app_usbd_hid_user_event_t event)
{
    switch (event) {
    case APP_USBD_HID_USER_EVT_IN_REPORT_DONE:
        m_rep_pending = false; m_done++;   /* ready to send the next report */
        break;
    case APP_USBD_HID_USER_EVT_OUT_REPORT_READY:
        /* host keepalive / output report -- just absorb it */
        break;
    default:
        break;
    }
}

static void usbd_user_ev_handler(app_usbd_event_type_t event)
{
    switch (event) {
    case APP_USBD_EVT_DRV_SUSPEND: app_usbd_suspend_req(); break;
    case APP_USBD_EVT_DRV_RESUME:  break;
    case APP_USBD_EVT_STARTED:     break;
    case APP_USBD_EVT_STOPPED:     app_usbd_disable(); break;
    case APP_USBD_EVT_POWER_DETECTED:
        if (!nrf_drv_usbd_is_enabled()) app_usbd_enable();
        break;
    case APP_USBD_EVT_POWER_REMOVED: app_usbd_stop(); break;
    case APP_USBD_EVT_POWER_READY:   app_usbd_start(); break;
    default: break;
    }
}

static void gzll_start(void)
{
    bool ok = nrf_gzll_init(NRF_GZLL_MODE_HOST);                      GAZELLE_ERROR_CODE_CHECK(ok);
    ok = nrf_gzll_set_base_address_0(PAIRING_BASE_ADDR);             GAZELLE_ERROR_CODE_CHECK(ok);
    ok = nrf_gzll_set_address_prefix_byte(PAIRING_PIPE, PAIRING_PREFIX); GAZELLE_ERROR_CODE_CHECK(ok);
    for (uint8_t pp = 1; pp <= 7; pp++) { ok = nrf_gzll_set_address_prefix_byte(pp, pp); GAZELLE_ERROR_CODE_CHECK(ok); }
    ok = nrf_gzll_set_channel_table(CHANNELS, sizeof(CHANNELS));     GAZELLE_ERROR_CODE_CHECK(ok);
    ok = nrf_gzll_set_rx_pipes_enabled(0xFF);                        GAZELLE_ERROR_CODE_CHECK(ok);
    ok = nrf_gzll_set_base_address_1(0x30880A55u);                   GAZELLE_ERROR_CODE_CHECK(ok);
    m_ack[0]=0x00; m_ack_len=1;
    nrf_gzll_add_packet_to_tx_fifo(PAIRING_PIPE, m_ack, m_ack_len);
    ok = nrf_gzll_enable();                                          GAZELLE_ERROR_CODE_CHECK(ok);
}

/* The app's own vector table (from gcc_startup). Aliased to a fresh C name to
 * avoid a type clash with the SDK's own __isr_vector declaration. */
extern uint32_t ghl_vtor_base[] __asm__("__isr_vector");

int main(void)
{
    ret_code_t ret;
    static const app_usbd_config_t usbd_config = { .ev_state_proc = usbd_user_ev_handler };

    /* Point the vector table at our own table. When running behind the USB DFU
     * bootloader the app is linked at 0x1000, so interrupts (incl. USBD) must be
     * re-vectored there; for a standalone 0x0 build this is a harmless no-op. */
    SCB->VTOR = (uint32_t)ghl_vtor_base;

    /* The USB DFU bootloader hands the CPU over with its own USBD peripheral and
     * NVIC lines still live. Quiesce them before we enable our own IRQs, or a
     * stray USBD interrupt vectors into uninitialised state and hard-faults.
     * (Harmless from a clean standalone boot: nothing is pending there.) */
    __disable_irq();
    NRF_USBD->INTENCLR = 0xFFFFFFFF;
    for (int i = 0; i < 8; i++) { NVIC->ICER[i] = 0xFFFFFFFF; NVIC->ICPR[i] = 0xFFFFFFFF; }
    __DSB(); __ISB();
    __enable_irq();

    ret = NRF_LOG_INIT(NULL); APP_ERROR_CHECK(ret);
    NRF_LOG_DEFAULT_BACKENDS_INIT();
    ret = nrf_drv_clock_init(); APP_ERROR_CHECK(ret);
    nrf_drv_clock_lfclk_request(NULL);
    while (!nrf_drv_clock_lfclk_is_running()) {}
    ret = app_timer_init(); APP_ERROR_CHECK(ret);

    NRF_LOG_INFO("GHL receiver: Gazell host + USB HID (12BA:074B)"); NRF_LOG_FLUSH();

    /* USB */
    ret = app_usbd_init(&usbd_config); APP_ERROR_CHECK(ret);
    app_usbd_class_inst_t const * cinst = app_usbd_hid_generic_class_inst_get(&m_hid);
    ret = app_usbd_class_append(cinst); APP_ERROR_CHECK(ret);

    /* Gazell */
    gzll_start();

    /* Bus-powered dongle: VBUS is always present. Relying on app_usbd_power_events_
     * enable() means USB only comes up on a fresh VBUS *detection edge* — which never
     * arrives when we boot out of the USB bootloader (VBUS was already up for DFU), so
     * the host never enumerates. Drive the USB power-up directly instead (the SDK's
     * USBD_POWER_DETECTION==false path). */
    app_usbd_enable();
    app_usbd_start();

    uint32_t last_data = 0;
    NRF_P0->DIRSET = (1u << 6);     /* pca10059 LD1 (green) as output */
    NRF_P0->OUTSET = (1u << 6);     /* LED off (active low) */
    uint32_t led_last_done = 0;
    for (;;) {
        while (app_usbd_event_queue_process()) { }
        if (m_new_data) {
            m_new_data = false;
            ret_code_t r = app_usbd_hid_generic_in_report_set(&m_hid, m_report, GHL_REPORT_LEN);
            if (r == NRF_SUCCESS) m_sent++; else m_sendfail++;
        }
        /* Activity LED: blink LD1 while the host is polling our input reports
         * (m_done advances only when the host reads a report). */
        if (m_done - led_last_done >= 16) { led_last_done = m_done; NRF_P0->OUT ^= (1u << 6); }
        if (m_data_count != last_data && (m_data_count & 0xFF) == 0) {
            NRF_LOG_INFO("data=%u sent=%u fail=%u done=%u frets=%02X",
                         m_data_count, m_sent, m_sendfail, m_done, m_data_snap[5]);
            NRF_LOG_FLUSH(); last_data = m_data_count;
        }
        UNUSED_RETURN_VALUE(NRF_LOG_PROCESS());
        __WFE();
    }
}

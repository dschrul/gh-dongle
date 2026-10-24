# SDK patch

Building from source needs one small change to the nRF5 SDK's generic HID class so it can
answer the PS3's `GET_REPORT(FEATURE)` recognition handshake with per-report-ID data (the
stock class only returns a single fixed feature buffer). The app provides the bytes via
`ghl_ps3_get_feature_report()` (in `firmware/main.c`).

**File:** `components/libraries/usbd/class/hid/generic/app_usbd_hid_generic.c`
**Function:** `hid_generic_on_get_report()`, the `FEATURE` branch.

```diff
     else if (p_setup_ev->setup.wValue.hb == APP_USBD_HID_REPORT_TYPE_FEATURE)
     {
+        /* GHL PS3 recognition handshake: answer GET_REPORT(FEATURE, id) with the
+         * device's magic bytes (defined in the application). Falls back to the
+         * generic feature buffer for any report id the app doesn't handle. */
+        extern uint8_t const * ghl_ps3_get_feature_report(uint8_t report_id, size_t * p_size);
+        p_rep_buffer = ghl_ps3_get_feature_report(p_setup_ev->setup.wValue.lb, &buffer_size);
+        if (p_rep_buffer == NULL)
         p_rep_buffer = app_usbd_hid_generic_feature_report_get(p_hinst, &buffer_size);
     }
```

That's the only SDK source change. Everything else (the extra USB source files and include
paths) is already wired up in `firmware/Makefile`.

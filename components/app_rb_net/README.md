# app_rb_net

The board's Wi-Fi station. Joins Vibe Mode's network (its shared settings, read
through `app_config`) with power save off, and rejoins 2 s after a drop. ESP-Iris
starts its TCP transport once the station has an address, so the Mac can install
and inspect the app over the network. Once on the network it sets the clock from
`pool.ntp.org` (SNTP), so the game knows the date (its trail of the day).

- **Contract:** `rb_net_start()` once (`ESP_ERR_NOT_FOUND` without a Vibe Mode
  network: ESP-Iris then works over USB only); `rb_net_up()` from any task.
- **Dependencies:** app_config, esp_wifi, esp_netif, esp_event, esp_timer.

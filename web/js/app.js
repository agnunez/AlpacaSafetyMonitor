/*  AlpacaApp – Front-end logic for Alpaca ESP32 Observatory Setup
 *  Talks to REST endpoints served by the ESP32 firmware.
 */
var AlpacaApp = (function () {
    "use strict";

    /* ── API key (interim auth) ──────────────────────────────── */

    var KEY_STORE = "alpacaApiKey";

    function getApiKey() {
        try { return window.localStorage.getItem(KEY_STORE) || ""; } catch (e) { return ""; }
    }

    function storeApiKey(k) {
        try {
            if (k) window.localStorage.setItem(KEY_STORE, k);
            else window.localStorage.removeItem(KEY_STORE);
        } catch (e) { }
    }

    // Every jQuery ajax call (REST, jsonFormer, OTA upload, WiFi) carries the key header
    $.ajaxSetup({
        beforeSend: function (xhr) {
            var k = getApiKey();
            if (k) xhr.setRequestHeader("X-Api-Key", k);
        }
    });

    $(document).ajaxError(function (ev, xhr) {
        if (xhr && xhr.status === 401) {
            $("#api-key-msg").text(I18N.t("API key required or wrong - enter it above")).css("color", "#ff8080");
        } else if (xhr && xhr.status === 429) {
            $("#api-key-msg").text(I18N.t("Too many failed attempts - authentication is locked for about 30 s")).css("color", "#ff8080");
        }
    });

    function setLocalApiKey() {
        storeApiKey($("#api-key-local").val());
        $("#api-key-msg").text(I18N.t(getApiKey() ? "key stored in this browser" : "key cleared")).css("color", "");
    }

    /* ── helpers ─────────────────────────────────────────────── */

    // Human readable error of a failed request. Handles the 400 validation answer
    // {"error":"validation failed","fields":[{"field":..,"message":..}]} and the 429 lockout.
    function errText(xhr, fallback) {
        if (xhr && xhr.status === 429) return I18N.t("Too many failed authentication attempts - wait about 30 s and retry");
        try {
            var j = JSON.parse(xhr.responseText);
            if (j && j.fields && j.fields.length) {
                var parts = [];
                $.each(j.fields, function (i, f) { parts.push(String(f.field) + ": " + String(f.message)); });
                return String(j.error || I18N.t("validation failed")) + " - " + parts.join("; ");
            }
            if (j && j.error) return String(j.error);
        } catch (e) { }
        return I18N.t(fallback);
    }

    // Warning banner: no API key configured / config.json was unreadable at boot
    function loadBanner() {
        api("GET", "/api/hardware").done(function (d) {
            var $b = $("#sec-banner").empty();
            if (!d.api_key_set) {
                $b.append($('<div class="alert alert-warning py-1 small"></div>').text(
                    I18N.t("No API key is configured: anyone on the network can change settings, flash firmware and operate the roof. Set one in the Hardware tab.")));
            }
            if (d.config_sanitized && d.config_sanitized.length) {
                $b.append($('<div class="alert alert-warning py-1 small"></div>').text(
                    I18N.t("Invalid stored values were replaced by defaults at boot: {list}. Review these settings.",
                        { list: d.config_sanitized.join(", ") })));
            }
            if (d.config_recovered) {
                $b.append($('<div class="alert alert-danger py-1 small"></div>').text(
                    I18N.t("The stored configuration could not be read and the defaults are in use. The damaged file was kept as /config.bad.json. Review all settings (or import a backup).")));
            }
        });
    }

    function api(method, url, data) {
        var opts = {
            method: method,
            url: url,
            dataType: "json",
            contentType: "application/json",
            timeout: 10000
        };
        if (data !== undefined) opts.data = JSON.stringify(data);
        return $.ajax(opts);
    }

    // HTML-escape any server supplied string before it is concatenated into markup
    function esc(v) {
        return String(v === undefined || v === null ? "" : v).replace(/[&<>"']/g, function (c) {
            return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c];
        });
    }

    // Alerts go into their own slot at the top of the target and never replace its content
    // (the targets are often the forms themselves: replacing them wiped the inputs on save).
    function alertSlot(sel, cls) {
        var $t = $(sel);
        var $slot = $t.children(".ui-alert");
        if (!$slot.length) $slot = $('<div class="ui-alert alert py-1 small"></div>').prependTo($t);
        return $slot.attr("class", "ui-alert alert py-1 small alert-" + (cls || "info"));
    }

    // Static (developer written) markup only; use showAlertText for anything from the device
    function showAlert(sel, msg, cls) {
        alertSlot(sel, cls).removeAttr("data-no-i18n").html(esc(I18N.t(msg)));
    }

    // Same as showAlert but the message is inserted as plain text (use for server strings)
    // (callers pass I18N.t() results or server strings: the slot is excluded from the translator)
    function showAlertText(sel, msg, cls) {
        alertSlot(sel, cls).attr("data-no-i18n", "").text(msg);
    }

    // Device-provided value: never run through the translator
    function dv(v) {
        return '<span data-no-i18n>' + esc(v) + '</span>';
    }

    // Table cell with device-provided text
    function dtd(v) {
        return $("<td></td>").attr("data-no-i18n", "").text(v);
    }

    // <p> with a (translated) status message
    function msgP(text) {
        return '<p class="text-muted small">' + esc(I18N.t(text)) + '</p>';
    }

    function badge(ok, label) {
        var cls = ok ? "badge-success" : "badge-danger";
        return '<span class="badge ' + cls + '">' + esc(I18N.t(label)) + '</span>';
    }

    function healthBadge(h) {
        var map = { OK: "badge-success", DEGRADED: "badge-warning", FAILED: "badge-danger" };
        return '<span class="badge ' + (map[h] || "badge-secondary") + '">' + esc(I18N.t(h)) + '</span>';
    }

    /* ── STATUS TAB ──────────────────────────────────────────── */

    function refreshStatus() {
        api("GET", "/api/wifi/status").done(function (d) {
            // piggyback WiFi info on status page if wanted
        });

        // Sensor health
        api("GET", "/api/sensors/health").done(function (d) {
            var $t = $('<table class="table table-sm table-bordered"></table>');
            $t.append('<thead><tr><th>Sensor</th><th>Health</th><th>Age</th><th>Values</th></tr></thead>');
            var $b = $("<tbody></tbody>");
            $.each(d.sensors || [], function (i, s) {
                var $tr = $("<tr></tr>");
                $tr.append(dtd(s.name));
                $tr.append($("<td></td>").html(healthBadge(String(s.health).replace(/[^A-Z]/g, ""))));
                $tr.append($("<td></td>").text(s.age_ms === null || s.age_ms === undefined ? I18N.t("N/A") : (s.age_ms / 1000).toFixed(0) + " s"));
                var parts = [];
                $.each(s.values || {}, function (k, v) {
                    parts.push(k + "=" + (v === null || v === undefined ? I18N.t("N/A") : Number(v).toFixed(k === "sky_brightness" ? 4 : 2)));
                });
                $tr.append(dtd(parts.join("  ")));
                $b.append($tr);
            });
            $t.append($b);
            $("#sensor-health").empty().append($t);
        }).fail(function () {
            showAlert("#sensor-health", "Failed to load sensor data", "danger");
        });

        // Safety state – read from Alpaca safety monitor endpoint
        $.when(api("GET", "/api/safety/state"), api("GET", "/api/dome")).done(function (rs, rd) {
            var d = rs[0], dm = rd[0] || {};
            var eff = dm.effective_safety;          // what Alpaca IsSafe and MQTT report
            var html = '<table class="table table-sm table-bordered">';
            html += '<tr><td><strong>Effective safety</strong></td><td>' +
                badge(eff === "safe", eff === "safe" ? "SAFE" : (eff === "unknown" ? "UNKNOWN" : "UNSAFE")) + '</td></tr>';
            html += '<tr><td><strong>Verdict</strong></td><td>' + badge(!!d.is_safe, d.is_safe ? "SAFE" : "UNSAFE") +
                ' <small>' + dv(d.verdict || "") + '</small></td></tr>';
            html += '<tr><td><strong>State</strong></td><td>' + dv(d.state || "—") + '</td></tr>';
            if (d.metrics) {
                $.each(d.metrics, function (name, m) {
                    html += '<tr><td>' + dv(name) + '</td><td>' +
                        badge(m.safe, m.safe ? "safe" : "unsafe") +
                        ' <small>' + esc(I18N.t("val={v}", { v: typeof m.value === "number" ? m.value.toFixed(2) : I18N.t("N/A") })) + '</small></td></tr>';
                });
            }
            html += '</table>';
            $("#safety-status").html(html);
        }).fail(function () {
            showAlert("#safety-status", "Failed to load safety state", "danger");
        });
    }

    /* ── WIFI TAB ────────────────────────────────────────────── */

    function loadWifiStatus() {
        api("GET", "/api/wifi/status").done(function (d) {
            var html = '<table class="table table-sm table-bordered">';
            html += '<tr><td>Mode</td><td>' + dv(d.state || "?") + '</td></tr>';
            html += '<tr><td>SSID</td><td>' + dv(d.ssid || "—") + '</td></tr>';
            html += '<tr><td>IP</td><td>' + esc(d.ip || "—") + '</td></tr>';
            html += '<tr><td>RSSI</td><td>' + (d.rssi !== undefined ? esc(d.rssi) + " dBm" : "—") + '</td></tr>';
            html += '</table>';
            $("#wifi-status").html(html);
        });
    }

    var _storedNetworks = [];

    function loadWifiNetworks() {
        api("GET", "/api/wifi/networks").done(function (d) {
            // Endpoint returns a bare array
            var networks = Array.isArray(d) ? d : (d.networks || []);
            if (networks.length === 0) {
                $("#wifi-networks").html(msgP("No stored networks."));
                return;
            }
            _storedNetworks = networks;
            var $t = $('<table class="table table-sm table-bordered"></table>');
            $t.append('<thead><tr><th>SSID</th><th>Priority</th><th></th></tr></thead>');
            var $b = $("<tbody></tbody>");
            $.each(networks, function (i, n) {
                var $tr = $("<tr></tr>");
                $tr.append(dtd(n.ssid));
                $tr.append(dtd(n.priority));
                var $btn = $('<button class="btn btn-danger btn-sm py-0">Del</button>');
                $btn.on("click", function () { deleteWifi(i); });
                $tr.append($("<td></td>").append($btn));
                $b.append($tr);
            });
            $t.append($b);
            $("#wifi-networks").empty().append($t);
        });
    }

    function scanWifi() {
        $("#wifi-scan").html(msgP("Scanning..."));
        // Kick off async scan, then poll for results
        api("GET", "/api/wifi/scan").done(function (d) {
            if (d.scanning) {
                // Scan in progress, poll until done
                var pollCount = 0;
                var pollInterval = setInterval(function () {
                    pollCount++;
                    if (pollCount > 20) { // max ~10s
                        clearInterval(pollInterval);
                        $("#wifi-scan").html(msgP("Scan timed out. Try again."));
                        return;
                    }
                    api("GET", "/api/wifi/scan").done(function (r) {
                        if (!r.scanning) {
                            clearInterval(pollInterval);
                            renderScanResults(r.networks || []);
                        }
                    }).fail(function () {
                        clearInterval(pollInterval);
                        showAlert("#wifi-scan", "Scan failed", "danger");
                    });
                }, 500);
            } else {
                renderScanResults(d.networks || []);
            }
        }).fail(function () {
            showAlert("#wifi-scan", "Scan failed", "danger");
        });
    }

    function renderScanResults(networks) {
        if (networks.length === 0) {
            $("#wifi-scan").html(msgP("No networks found."));
            return;
        }
        var $t = $('<table class="table table-sm table-bordered"></table>');
        $t.append('<thead><tr><th>SSID</th><th>RSSI</th><th>Enc</th><th></th></tr></thead>');
        var $b = $("<tbody></tbody>");
        $.each(networks, function (i, n) {
            var $tr = $("<tr></tr>");
            $tr.append(dtd(n.ssid));
            $tr.append(dtd(n.rssi));
            $tr.append($("<td></td>").attr("data-no-i18n", "").text(I18N.t(n.open ? "net::Open" : "Yes")));
            var $btn = $('<button class="btn btn-primary btn-sm py-0">Select</button>');
            $btn.on("click", function () { $("#wifi-ssid").val(n.ssid); });
            $tr.append($("<td></td>").append($btn));
            $b.append($tr);
        });
        $t.append($b);
        $("#wifi-scan").empty().append($t);
    }

    function connectWifi() {
        var ssid = $("#wifi-ssid").val().trim();
        var pass = $("#wifi-pass").val();
        if (!ssid) { alert(I18N.t("Enter SSID")); return; }
        api("POST", "/api/wifi/connect", { ssid: ssid, password: pass }).done(function (d) {
            showAlertText("#wifi-scan", I18N.t("Connecting to {ssid}...", { ssid: ssid }), "success");
            setTimeout(function () { loadWifiStatus(); loadWifiNetworks(); }, 5000);
        }).fail(function (xhr) {
            showAlertText("#wifi-scan", errText(xhr, "Connect request failed"), "danger");
        });
    }

    // Firmware route: DELETE /api/wifi/networks {"ssid": ...}
    function deleteWifi(index) {
        var n = _storedNetworks[index];
        if (!n) return;
        api("DELETE", "/api/wifi/networks", { ssid: n.ssid }).done(function () {
            loadWifiNetworks();
        }).fail(function (xhr) {
            showAlertText("#wifi-scan", errText(xhr, "Delete failed"), "danger");
        });
    }

    function startAP() {
        api("POST", "/api/wifi/ap").done(function () {
            showAlert("#wifi-scan", "AP mode started. Connect to the ESP32 AP.", "warning");
        }).fail(function (xhr) {
            showAlertText("#wifi-scan", errText(xhr, "Could not start AP mode"), "danger");
        });
    }

    /* ── DEVICES TAB (Alpaca jsonFormer) ─────────────────────── */

    // Characters allowed in element ids / selectors (device type and number come from the device)
    function devKey(v) { return String(v).replace(/[^A-Za-z0-9_-]/g, ""); }

    function loadDevices() {
        api("GET", "/management/v1/configureddevices").done(function (d) {
            var devices = d.Value || [];
            var links = "";
            var firstId = null;
            $.each(devices, function (i, dev) {
                var id = "dev-" + devKey(dev.DeviceType) + "-" + devKey(dev.DeviceNumber);
                if (i === 0) firstId = id;
                links += '<li class="nav-item"><a class="nav-link' + (i === 0 ? " active" : "") +
                    '" data-toggle="tab" data-no-i18n href="#' + id + '">' +
                    esc(dev.DeviceName) + ' (' + esc(dev.DeviceType) + ')' + '</a></li>';
            });
            $("#device-links").html(links);

            var forms = "";
            $.each(devices, function (i, dev) {
                var id = "dev-" + devKey(dev.DeviceType) + "-" + devKey(dev.DeviceNumber);
                forms += '<div class="tab-pane fade' + (i === 0 ? " show active" : "") +
                    '" id="' + id + '" data-device-type="' + esc(dev.DeviceType) +
                    '" data-device-number="' + esc(dev.DeviceNumber) + '">';
                forms += '<div class="jf-container"></div></div>';
            });
            $("#device-form-container").html(forms);

            // Load each device's jsonFormer form
            $.each(devices, function (i, dev) {
                var id = "dev-" + devKey(dev.DeviceType) + "-" + devKey(dev.DeviceNumber);
                var url = "/api/v1/" + dev.DeviceType.toLowerCase() + "/" +
                    dev.DeviceNumber + "/jsondata";
                api("GET", url).done(function (schema) {
                    $("#" + id + " .jf-container").jsonFormer({ title: dev.DeviceName, jsonObject: schema });
                });
            });
        });
    }

    function initDeviceButtons() {
        $("#device-refresh").click(function () { loadDevices(); });
        $("#device-update").click(function () {
            var pane = $("#device-form-container .tab-pane.active");
            var type = pane.data("device-type");
            var num = pane.data("device-number");
            var data = pane.find(".jf-container").jsonFormer("formData");
            var url = "/api/v1/" + type.toLowerCase() + "/" + num + "/jsondata";
            api("PUT", url, data).done(function () {
                showAlert("#device-form-container", "Updated (not saved to flash)", "success");
            }).fail(function () {
                showAlert("#device-form-container", "Update failed", "danger");
            });
        });
        $("#device-save").click(function () {
            api("PUT", "/management/v1/server/save").done(function () {
                showAlert("#device-form-container", "Saved to flash", "success");
            }).fail(function () {
                showAlert("#device-form-container", "Save failed", "danger");
            });
        });
    }

    /* ── HARDWARE TAB ────────────────────────────────────────── */

    function loadHardware() {
        api("GET", "/api/hardware").done(function (d) {
            $("#hw-hostname").val(d.hostname || "");
            $("#hw-ntp").val(d.ntp_server || "");
            $("#hw-time-synced").text(d.time_synced ? "synchronised" : "not synchronised");
            $("#hw-sda").val(d.i2c_sda);
            $("#hw-scl").val(d.i2c_scl);
            $("#hw-bme-addr").val(d.bme280_addr ? "0x" + d.bme280_addr.toString(16).toUpperCase() : "");
            $("#hw-mlx-addr").val(d.mlx90614_addr ? "0x" + d.mlx90614_addr.toString(16).toUpperCase() : "");
            $("#hw-tsl-enabled").prop("checked", !!d.tsl2591_enabled);
            $("#hw-led").val(d.wifi_led_pin);
            $("#hw-interval").val(d.measure_interval_ms);
            $("#hw-sqm-offset").val(d.sqm_offset);
            $("#hw-apikey-state").text(d.api_key_set ? "set" : "not set");
            $("#hw-apikey").val("");
            $("#hw-apikey-clear").prop("checked", false);
            $("#hw-appw-state").text(d.ap_password_set ? "set" : "open AP");
            $("#hw-appw").val("");
            $("#hw-appw-clear").prop("checked", false);
        }).fail(function () {
            showAlert("#hw-form", "Failed to load hardware settings", "danger");
        });
    }

    function saveHardware() {
        var data = {
            hostname: $("#hw-hostname").val().trim(),
            ntp_server: $("#hw-ntp").val().trim(),
            i2c_sda: parseInt($("#hw-sda").val(), 10),
            i2c_scl: parseInt($("#hw-scl").val(), 10),
            bme280_addr: parseInt($("#hw-bme-addr").val(), 16),
            mlx90614_addr: parseInt($("#hw-mlx-addr").val(), 16),
            tsl2591_enabled: $("#hw-tsl-enabled").is(":checked"),
            wifi_led_pin: parseInt($("#hw-led").val(), 10),
            measure_interval_ms: parseInt($("#hw-interval").val(), 10),
            sqm_offset: parseFloat($("#hw-sqm-offset").val())
        };
        // Empty numeric inputs are left out so the device keeps its current value
        $.each(data, function (k, v) { if (typeof v === "number" && isNaN(v)) delete data[k]; });
        var newAp = $("#hw-appw").val();
        if ($("#hw-appw-clear").is(":checked")) data.ap_password = "";
        else if (newAp) data.ap_password = newAp;
        var newKey = $("#hw-apikey").val();
        var clearKey = $("#hw-apikey-clear").is(":checked");
        if (clearKey) data.api_key = "";
        else if (newKey) data.api_key = newKey;
        api("POST", "/api/hardware", data).done(function (r) {
            if (clearKey) { storeApiKey(""); $("#api-key-local").val(""); }
            else if (newKey) { storeApiKey(newKey); $("#api-key-local").val(newKey); }
            showAlertText("#hw-form", I18N.t((r && r.reboot_required)
                ? "Hardware settings saved. Reboot required for hostname / TSL2591 changes."
                : "Hardware settings saved."), (r && r.reboot_required) ? "warning" : "success");
            loadHardware();
            loadBanner();
        }).fail(function (xhr) {
            showAlertText("#hw-form", errText(xhr, "Save failed"), "danger");
        });
    }

    /* ── SAFETY TAB ──────────────────────────────────────────── */

    function loadSafety() {
        api("GET", "/api/safety").done(function (d) {
            var html = '';
            var metrics = ["temperature", "sky_temp", "humidity", "dew_margin"];
            var labels = { temperature: "Ambient Temp", sky_temp: "Sky Temp", humidity: "Humidity", dew_margin: "Dew Margin" };

            $.each(metrics, function (i, key) {
                var t = d[key] || {};
                html += '<div class="card mb-2"><div class="card-body py-2">';
                html += '<h6>' + esc(labels[key] || key) + '</h6>';
                html += '<div class="form-group row mb-1">';
                html += '<label class="col-sm-4 col-form-label col-form-label-sm">Enabled</label>';
                html += '<div class="col-sm-8"><div class="custom-control custom-switch mt-1">';
                html += '<input type="checkbox" class="custom-control-input" id="sf-' + key + '-en"' +
                    (t.enabled ? ' checked' : '') + '>';
                html += '<label class="custom-control-label" for="sf-' + key + '-en">Enable</label>';
                html += '</div></div></div>';
                html += '<div class="form-group row mb-1">';
                html += '<label class="col-sm-4 col-form-label col-form-label-sm">Veto</label>';
                html += '<div class="col-sm-8"><div class="custom-control custom-switch mt-1">';
                html += '<input type="checkbox" class="custom-control-input" id="sf-' + key + '-veto"' +
                    (t.veto ? ' checked' : '') + '>';
                html += '<label class="custom-control-label" for="sf-' + key + '-veto">Unsafe on this metric alone forces UNSAFE</label>';
                html += '</div></div></div>';
                html += row("sf-" + key + "-arm", "Arm (safe)", t.arm);
                html += row("sf-" + key + "-disarm", "Disarm (unsafe)", t.disarm);
                html += row("sf-" + key + "-weight", "Weight", t.weight);
                html += '</div></div>';
            });

            html += '<hr>';
            html += row("sf-delay-open", "Delay to Open (s)", d.delay_to_open_s);
            html += row("sf-delay-close", "Delay to Close (s)", d.delay_to_close_s);
            html += row("sf-trend-window", "Trend Window (s)", d.trend_window_s);
            html += row("sf-trend-thresh", "Humidity trend threshold (%RH/min)", d.trend_threshold);
            html += row("sf-sky-trend", "Sky temperature trend threshold (&deg;C/min)", d.sky_trend_threshold);
            html += row("sf-stale-min", "Sensor stale limit, minimum (ms)", d.stale_min_ms);
            html += row("sf-stale-factor", "Sensor stale limit, x measure interval", d.stale_interval_factor);

            $("#safety-form").html(html);
        }).fail(function () {
            showAlert("#safety-form", "Failed to load safety settings", "danger");
        });
    }

    function row(id, label, val) {
        return '<div class="form-group row mb-1">' +
            '<label class="col-sm-4 col-form-label col-form-label-sm">' + label + '</label>' +
            '<div class="col-sm-8"><input type="number" step="any" class="form-control form-control-sm" id="' +
            id + '" value="' + esc(val !== undefined ? val : "") + '"></div></div>';
    }

    function saveSafety() {
        var metrics = ["temperature", "sky_temp", "humidity", "dew_margin"];
        var data = {};
        $.each(metrics, function (i, key) {
            data[key] = {
                enabled: $("#sf-" + key + "-en").is(":checked"),
                veto: $("#sf-" + key + "-veto").is(":checked"),
                arm: parseFloat($("#sf-" + key + "-arm").val()),
                disarm: parseFloat($("#sf-" + key + "-disarm").val()),
                weight: parseFloat($("#sf-" + key + "-weight").val())
            };
        });
        data.delay_to_open_s = parseFloat($("#sf-delay-open").val());
        data.delay_to_close_s = parseFloat($("#sf-delay-close").val());
        data.trend_window_s = parseFloat($("#sf-trend-window").val());
        data.trend_threshold = parseFloat($("#sf-trend-thresh").val());
        data.sky_trend_threshold = parseFloat($("#sf-sky-trend").val());
        data.stale_min_ms = parseInt($("#sf-stale-min").val(), 10);
        data.stale_interval_factor = parseInt($("#sf-stale-factor").val(), 10);
        // Drop NaN (empty inputs) so the device keeps its current value
        $.each(["temperature", "sky_temp", "humidity", "dew_margin"], function (i, key) {
            $.each(data[key], function (k, v) { if (typeof v === "number" && isNaN(v)) delete data[key][k]; });
        });
        $.each(data, function (k, v) { if (typeof v === "number" && isNaN(v)) delete data[k]; });

        api("POST", "/api/safety", data).done(function () {
            showAlert("#safety-form", "Safety settings saved", "success");
        }).fail(function (xhr) {
            showAlertText("#safety-form", errText(xhr, "Save failed"), "danger");
        });
    }

    /* ── DOME TAB ────────────────────────────────────────────── */

    var _domePollTimer = null;

    function domeSections() {
        var t = parseInt($("#dome-driver").val(), 10);
        $("#dome-sec-hb").toggle(t === 1);
        $("#dome-sec-gate").toggle(t === 2);
    }

    function loadDome() {
        api("GET", "/api/dome").done(function (d) {
            $("#dome-driver").val(String(d.driver_type));
            $("#dome-confirm-driver").prop("checked", false);
            $("#dome-hb-rpwm").val(d.hb_rpwm_pin);
            $("#dome-hb-lpwm").val(d.hb_lpwm_pin);
            $("#dome-hb-en").val(d.hb_en_pin);
            $("#dome-hb-isr").val(d.hb_is_r_pin);
            $("#dome-hb-isl").val(d.hb_is_l_pin);
            $("#dome-hb-freq").val(d.hb_pwm_freq);
            $("#dome-hb-ramp").val(d.hb_ramp_ms);
            $("#dome-hb-duty").val(d.hb_max_duty_pct);
            $("#dome-hb-oc").val(d.hb_overcurrent_raw);
            $("#dome-hb-blank").val(d.hb_blanking_ms);
            $("#dome-gate-pin").val(d.gate_pin);
            $("#dome-gate-alow").prop("checked", !!d.gate_active_low);
            $("#dome-eo-pin").val(d.endstop_open_pin);
            $("#dome-ec-pin").val(d.endstop_close_pin);
            $("#dome-actlow").prop("checked", !!d.endstop_active_low);
            $("#dome-btn-open").val(d.button_open_pin);
            $("#dome-btn-close").val(d.button_close_pin);
            $("#dome-btn-stop").val(d.button_stop_pin);
            $("#dome-beacon-pin").val(d.beacon_pin);
            $("#dome-beacon-high").prop("checked", !!d.beacon_active_high);
            $("#dome-tmove").val(d.move_timeout_ms);
            $("#dome-trev").val(d.reversal_ms);
            $("#dome-tdeb").val(d.debounce_ms);
            $("#dome-tretry").val(d.retry_pause_ms);
            $("#dome-prewarn").val(d.prewarn_ms);
            $("#dome-mintravel").val(d.min_travel_ms);
            $("#dome-estrel").val(d.endstop_release_ms);
            $("#dome-ovr-exp").val(d.override_expiry_s);
            $("#dome-stale").val(d.stale_safety_ms);
            $("#dome-grace").val(d.boot_grace_ms);
            $("#dome-supbo").val(d.supervisor_backoff_ms);
            $("#dome-supmax").val(d.supervisor_max_attempts);
            $("#dome-override").prop("checked", !!d.safety_override);
            domeSections();
            updateDomeStatus(d);
        }).fail(function () {
            showAlert("#dome-form", "Failed to load dome settings", "danger");
        });
    }

    function updateDomeStatus(d) {
        var names = ["Open", "Closed", "Opening", "Closing", "Error"];
        var s = (typeof d.shutter_status === "number") ? d.shutter_status : -1;
        var name = (s >= 0 && s <= 4) ? names[s] : (d.shutter_name || "Unknown");
        $("#dome-state").text(I18N.t("state::" + name));
        $("#dome-clear-error").toggle(s === 4);
        $("#dome-reason").text(d.shutter_reason || "");
        $("#dome-drvname").text(d.driver_name || "");
        var faults = ["none", "overcurrent", "sense saturated", "unconfigured"];
        $("#dome-fault").text(faults[d.driver_fault] ? I18N.t(faults[d.driver_fault]) : "");
        $("#dome-cause").text(d.error_cause || "");
        $("#dome-effsafe").text(d.effective_safety ? I18N.t(d.effective_safety) : "");
        $("#dome-safeage").text((typeof d.safety_age_ms === "number") ? d.safety_age_ms : "");
        $("#dome-alarm").text(d.alarm_reason || "");
        $("#dome-alarm-row").toggle(!!d.alarm);
        $("#dome-eo").html(badge(!!d.endstop_open, d.endstop_open ? "TRIGGERED" : "open"));
        $("#dome-ec").html(badge(!!d.endstop_closed, d.endstop_closed ? "TRIGGERED" : "open"));
    }

    function refreshDomeStatus() {
        api("GET", "/api/dome").done(function (d) {
            updateDomeStatus(d);
        });
    }

    function saveDome() {
        function iv(id) { return parseInt($(id).val(), 10); }
        var data = {
            driver_type: iv("#dome-driver"),
            confirm_driver_change: $("#dome-confirm-driver").is(":checked"),
            hb_rpwm_pin: iv("#dome-hb-rpwm"),
            hb_lpwm_pin: iv("#dome-hb-lpwm"),
            hb_en_pin: iv("#dome-hb-en"),
            hb_is_r_pin: iv("#dome-hb-isr"),
            hb_is_l_pin: iv("#dome-hb-isl"),
            hb_pwm_freq: iv("#dome-hb-freq"),
            hb_ramp_ms: iv("#dome-hb-ramp"),
            hb_max_duty_pct: iv("#dome-hb-duty"),
            hb_overcurrent_raw: iv("#dome-hb-oc"),
            hb_blanking_ms: iv("#dome-hb-blank"),
            gate_pin: iv("#dome-gate-pin"),
            gate_active_low: $("#dome-gate-alow").is(":checked"),
            endstop_open_pin: iv("#dome-eo-pin"),
            endstop_close_pin: iv("#dome-ec-pin"),
            endstop_active_low: $("#dome-actlow").is(":checked"),
            button_open_pin: iv("#dome-btn-open"),
            button_close_pin: iv("#dome-btn-close"),
            button_stop_pin: iv("#dome-btn-stop"),
            beacon_pin: iv("#dome-beacon-pin"),
            beacon_active_high: $("#dome-beacon-high").is(":checked"),
            move_timeout_ms: iv("#dome-tmove"),
            reversal_ms: iv("#dome-trev"),
            debounce_ms: iv("#dome-tdeb"),
            retry_pause_ms: iv("#dome-tretry"),
            prewarn_ms: iv("#dome-prewarn"),
            min_travel_ms: iv("#dome-mintravel"),
            endstop_release_ms: iv("#dome-estrel"),
            override_expiry_s: iv("#dome-ovr-exp"),
            stale_safety_ms: iv("#dome-stale"),
            boot_grace_ms: iv("#dome-grace"),
            supervisor_backoff_ms: iv("#dome-supbo"),
            supervisor_max_attempts: iv("#dome-supmax"),
            safety_override: $("#dome-override").is(":checked")
        };
        // Drop NaN fields (empty inputs) so the device keeps its current value
        $.each(data, function (k, v) { if (typeof v === "number" && isNaN(v)) delete data[k]; });
        api("POST", "/api/dome", data).done(function (r) {
            if (r && r.reboot_required) {
                showAlert("#dome-form", "Dome settings saved. Reboot required for driver / pin changes to take effect.", "warning");
            } else {
                showAlert("#dome-form", "Dome settings saved", "success");
            }
        }).fail(function (xhr) {
            showAlertText("#dome-form", errText(xhr, "Save failed"), "danger");
        });
    }

    // Roof commands over the authenticated REST routes (same pre-check / queue as Alpaca).
    // The JSON answer {"success","result","error"} is shown as plain text.
    function domeCommand(route, okText, cls) {
        api("POST", "/api/dome/" + route).done(function (r) {
            showAlertText("#dome-form", I18N.t(okText) + (r && r.result ? " (" + r.result + ")" : ""), cls);
            refreshDomeStatus();
        }).fail(function (xhr) {
            showAlertText("#dome-form", errText(xhr, "Command failed") +
                (xhr.responseJSON && xhr.responseJSON.result ? " (" + xhr.responseJSON.result + ")" : ""), "warning");
            refreshDomeStatus();
        });
    }

    function domeOpen()  { domeCommand("open",  "Open command sent", "success"); }
    function domeClose() { domeCommand("close", "Close command sent", "success"); }
    function domeAbort() { domeCommand("abort", "Abort sent", "warning"); }
    function domeClearError() { domeCommand("clear_error", "Error cleared", "success"); }

    function startDomePoll() {
        stopDomePoll();
        _domePollTimer = setInterval(refreshDomeStatus, 5000);
    }

    function stopDomePoll() {
        if (_domePollTimer) {
            clearInterval(_domePollTimer);
            _domePollTimer = null;
        }
    }

    /* ── MQTT TAB ────────────────────────────────────────────── */

    function loadMqtt() {
        api("GET", "/api/mqtt").done(function (d) {
            $("#mqtt-enabled").prop("checked", d.enabled);
            $("#mqtt-broker").val(d.broker || "");
            $("#mqtt-port").val(d.port || 1883);
            $("#mqtt-user").val(d.username || "");
            $("#mqtt-pass").val("");
            $("#mqtt-pass-clear").prop("checked", false);
            $("#mqtt-pass-state").text(d.password_set ? "password set" : "no password");
            $("#mqtt-topic").val(d.topic_prefix || "");
            $("#mqtt-interval").val(d.publish_interval_ms);
        }).fail(function () {
            showAlert("#mqtt-form", "Failed to load MQTT settings", "danger");
        });
    }

    function saveMqtt() {
        var data = {
            enabled: $("#mqtt-enabled").is(":checked"),
            broker: $("#mqtt-broker").val().trim(),
            port: parseInt($("#mqtt-port").val(), 10),
            username: $("#mqtt-user").val(),
            topic_prefix: $("#mqtt-topic").val().trim(),
            publish_interval_ms: parseInt($("#mqtt-interval").val(), 10)
        };
        // password: absent = keep the stored one, "" = clear it
        if ($("#mqtt-pass-clear").is(":checked")) data.password = "";
        else if ($("#mqtt-pass").val()) data.password = $("#mqtt-pass").val();
        $.each(data, function (k, v) { if (typeof v === "number" && isNaN(v)) delete data[k]; });
        api("POST", "/api/mqtt", data).done(function () {
            showAlert("#mqtt-form", "MQTT settings saved", "success");
            loadMqtt();
        }).fail(function (xhr) {
            showAlertText("#mqtt-form", errText(xhr, "Save failed"), "danger");
        });
    }

    /* ── OTA TAB ─────────────────────────────────────────────── */

    function loadVersion() {
        api("GET", "/api/ota/version").done(function (d) {
            $("#ota-version").attr("data-no-i18n", "").text(d.version || I18N.t("unknown"));
        });
    }

    // Shared upload for the firmware (/api/ota/upload) and the filesystem image (/api/ota/fs)
    function uploadImage(url, fileId, md5Id, field, what) {
        var fileInput = document.getElementById(fileId);
        if (!fileInput.files.length) { alert(I18N.t("Select a .bin file first")); return; }

        var file = fileInput.files[0];
        if (!file.name.endsWith(".bin")) { alert(I18N.t("File must be a .bin image")); return; }
        var md5 = ($("#" + md5Id).val() || "").trim();
        if (md5 && !/^[0-9a-fA-F]{32}$/.test(md5)) { alert(I18N.t("MD5 must be 32 hex characters (or empty)")); return; }
        if (field === "filesystem" &&
            !confirm(I18N.t("The filesystem image is replaced. Settings (config.json, Alpaca names) are preserved and restored automatically; WiFi, API key and passwords are in NVS. Continue?"))) return;

        var formData = new FormData();
        formData.append(field, file);

        var $bar = $("#ota-progress-bar");
        var $progress = $bar.find(".progress-bar");
        $bar.show();
        $progress.css("width", "0%").text("0%");
        $("#ota-status").html("");

        $.ajax({
            url: url,
            type: "POST",
            data: formData,
            processData: false,
            contentType: false,
            dataType: "json",
            timeout: 180000,
            beforeSend: function (xhr) {
                var k = getApiKey();
                if (k) xhr.setRequestHeader("X-Api-Key", k);
                if (md5) xhr.setRequestHeader("X-Update-MD5", md5);
            },
            xhr: function () {
                var xhr = new XMLHttpRequest();
                xhr.upload.addEventListener("progress", function (e) {
                    if (e.lengthComputable) {
                        var pct = Math.round(e.loaded / e.total * 100);
                        $progress.css("width", pct + "%").text(pct + "%");
                    }
                });
                return xhr;
            },
            success: function (d) {
                $progress.css("width", "100%").text("100%");
                showAlertText("#ota-status", I18N.t(field === "firmware" ? "Firmware uploaded. Rebooting..." : "Filesystem image uploaded. Rebooting..."), "success");
                setTimeout(function () { location.reload(); }, 12000);
            },
            error: function (xhr) {
                var msg = errText(xhr, "Upload failed");
                if (xhr.status === 409) msg = errText(xhr, "Refused (roof moving or another update running)");
                showAlertText("#ota-status", msg, "danger");
            }
        });
    }

    function uploadFirmware() {
        uploadImage("/api/ota/upload", "ota-file", "ota-md5", "firmware", "Firmware");
    }

    function uploadFilesystem() {
        uploadImage("/api/ota/fs", "ota-fs-file", "ota-fs-md5", "filesystem", "Filesystem image");
    }

    /* ── BACKUP TAB ──────────────────────────────────────────── */

    function exportSettings() {
        // Plain navigation cannot send the X-Api-Key header, so fetch as a blob and download it
        var xhr = new XMLHttpRequest();
        xhr.open("GET", "/api/settings/export");
        var k = getApiKey();
        if (k) xhr.setRequestHeader("X-Api-Key", k);
        xhr.responseType = "blob";
        xhr.onload = function () {
            if (xhr.status === 200) {
                var url = window.URL.createObjectURL(xhr.response);
                var a = document.createElement("a");
                a.href = url;
                a.download = "alpaca_settings.json";
                document.body.appendChild(a);
                a.click();
                document.body.removeChild(a);
                window.URL.revokeObjectURL(url);
            } else if (xhr.status === 401) {
                $("#api-key-msg").text(I18N.t("API key required or wrong - enter it above")).css("color", "#ff8080");
            } else if (xhr.status === 429) {
                $("#api-key-msg").text(I18N.t("Too many failed attempts - authentication is locked for about 30 s")).css("color", "#ff8080");
            } else {
                showAlertText("#backup-status", I18N.t("Export failed (HTTP {code})", { code: xhr.status }), "danger");
            }
        };
        xhr.onerror = function () { showAlert("#backup-status", "Export failed", "danger"); };
        xhr.send();
    }

    function importSettings() {
        var fileInput = document.getElementById("import-file");
        if (!fileInput.files.length) { alert(I18N.t("Select a JSON file first")); return; }

        var reader = new FileReader();
        reader.onload = function (e) {
            var text = e.target.result;
            var json;
            try { json = JSON.parse(text); } catch (err) {
                showAlert("#backup-status", "Invalid JSON file", "danger");
                return;
            }
            api("POST", "/api/settings/import", json).done(function (d) {
                if (d.success) {
                    showAlertText("#backup-status", I18N.t(d.reboot_required
                        ? "Settings imported. Reboot required for pin / driver / hostname changes."
                        : "Settings imported successfully."), d.reboot_required ? "warning" : "success");
                    loadBanner();
                } else {
                    showAlertText("#backup-status", I18N.t("Import failed: {err}", { err: d.error || I18N.t("unknown") }), "danger");
                }
            }).fail(function (xhr) {
                showAlertText("#backup-status", I18N.t("Import rejected (nothing was applied): {err}", { err: errText(xhr, "request failed") }), "danger");
            });
        };
        reader.readAsText(fileInput.files[0]);
    }

    /* ── INIT ────────────────────────────────────────────────── */

    function init() {
        // Load default data for first visible tab
        refreshStatus();
        loadBanner();

        // Tab change handlers – lazy load data
        $('a[data-toggle="tab"]').on("shown.bs.tab", function (e) {
            var target = $(e.target).attr("href");
            // Stop dome polling whenever leaving the dome tab
            stopDomePoll();
            switch (target) {
                case "#tab-status":  refreshStatus(); break;
                case "#tab-wifi":    loadWifiStatus(); loadWifiNetworks(); break;
                case "#tab-devices": loadDevices(); break;
                case "#tab-hardware": loadHardware(); break;
                case "#tab-safety":  loadSafety(); break;
                case "#tab-dome":    loadDome(); startDomePoll(); break;
                case "#tab-mqtt":    loadMqtt(); break;
                case "#tab-ota":     loadVersion(); break;
            }
        });

        // Language switch: regenerate the texts that were composed in JS (no forms are reloaded)
        I18N.onChange = function () {
            var active = $("#main-tabs a.active").attr("href");
            if (active === "#tab-status") refreshStatus();
            else if (active === "#tab-wifi") { loadWifiStatus(); loadWifiNetworks(); }
            else if (active === "#tab-dome") refreshDomeStatus();
            loadBanner();
        };

        initDeviceButtons();
        $("#api-key-local").val(getApiKey());
        $("#dome-driver").on("change", domeSections);

        // /setup#tab-xyz (target of the ASCOM /setup/v1/{type}/{n}/setup redirect)
        if (/^#tab-[a-z]+$/.test(location.hash)) {
            $('#main-tabs a[href="' + location.hash + '"]').tab("show");
        }
    }

    $(document).ready(init);

    /* ── PUBLIC API ──────────────────────────────────────────── */

    return {
        setLocalApiKey: setLocalApiKey,
        refreshStatus: refreshStatus,
        scanWifi: scanWifi,
        connectWifi: connectWifi,
        deleteWifi: deleteWifi,
        startAP: startAP,
        loadHardware: loadHardware,
        saveHardware: saveHardware,
        loadSafety: loadSafety,
        saveSafety: saveSafety,
        loadDome: loadDome,
        saveDome: saveDome,
        domeOpen: domeOpen,
        domeClose: domeClose,
        domeAbort: domeAbort,
        domeClearError: domeClearError,
        refreshDomeStatus: refreshDomeStatus,
        loadMqtt: loadMqtt,
        saveMqtt: saveMqtt,
        uploadFirmware: uploadFirmware,
        uploadFilesystem: uploadFilesystem,
        exportSettings: exportSettings,
        importSettings: importSettings,
        loadVersion: loadVersion
    };

})();

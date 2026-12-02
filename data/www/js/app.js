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
            $("#api-key-msg").text("API key required or wrong - enter it above").css("color", "#ff8080");
        }
    });

    function setLocalApiKey() {
        storeApiKey($("#api-key-local").val());
        $("#api-key-msg").text(getApiKey() ? "key stored in this browser" : "key cleared").css("color", "");
    }

    /* ── helpers ─────────────────────────────────────────────── */

    function errText(xhr, fallback) {
        try {
            var j = JSON.parse(xhr.responseText);
            if (j && j.error) return String(j.error);
        } catch (e) { }
        return fallback;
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

    function showAlert(sel, msg, cls) {
        cls = cls || "info";
        $(sel).html('<div class="alert alert-' + cls + ' py-1 small">' + msg + '</div>');
    }

    // Same as showAlert but the message is inserted as plain text (use for server strings)
    function showAlertText(sel, msg, cls) {
        cls = cls || "info";
        var $d = $('<div class="alert py-1 small"></div>').addClass("alert-" + cls).text(msg);
        $(sel).empty().append($d);
    }

    function badge(ok, label) {
        var cls = ok ? "badge-success" : "badge-danger";
        return '<span class="badge ' + cls + '">' + label + '</span>';
    }

    function healthBadge(h) {
        var map = { OK: "badge-success", DEGRADED: "badge-warning", FAILED: "badge-danger" };
        return '<span class="badge ' + (map[h] || "badge-secondary") + '">' + h + '</span>';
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
                $tr.append($("<td></td>").text(s.name));
                $tr.append($("<td></td>").html(healthBadge(String(s.health).replace(/[^A-Z]/g, ""))));
                $tr.append($("<td></td>").text(s.age_ms === null || s.age_ms === undefined ? "N/A" : (s.age_ms / 1000).toFixed(0) + " s"));
                var parts = [];
                $.each(s.values || {}, function (k, v) {
                    parts.push(k + "=" + (v === null || v === undefined ? "N/A" : Number(v).toFixed(k === "sky_brightness" ? 4 : 2)));
                });
                $tr.append($("<td></td>").text(parts.join("  ")));
                $b.append($tr);
            });
            $t.append($b);
            $("#sensor-health").empty().append($t);
        }).fail(function () {
            showAlert("#sensor-health", "Failed to load sensor data", "danger");
        });

        // Safety state – read from Alpaca safety monitor endpoint
        api("GET", "/api/safety/state").done(function (d) {
            var html = '<table class="table table-sm table-bordered">';
            html += '<tr><td><strong>Safe</strong></td><td>' + badge(d.safe, d.safe ? "SAFE" : "UNSAFE") + '</td></tr>';
            html += '<tr><td><strong>State</strong></td><td>' + (d.state || "—") + '</td></tr>';
            if (d.metrics) {
                $.each(d.metrics, function (name, m) {
                    html += '<tr><td>' + name + '</td><td>' +
                        badge(m.safe, m.safe ? "safe" : "unsafe") +
                        ' <small>val=' + (m.value !== undefined ? m.value.toFixed(2) : "N/A") + '</small></td></tr>';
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
            html += '<tr><td>Mode</td><td>' + (d.state || "?") + '</td></tr>';
            html += '<tr><td>SSID</td><td>' + (d.ssid || "—") + '</td></tr>';
            html += '<tr><td>IP</td><td>' + (d.ip || "—") + '</td></tr>';
            html += '<tr><td>RSSI</td><td>' + (d.rssi !== undefined ? d.rssi + " dBm" : "—") + '</td></tr>';
            html += '</table>';
            $("#wifi-status").html(html);
        });
    }

    function loadWifiNetworks() {
        api("GET", "/api/wifi/networks").done(function (d) {
            // Endpoint returns a bare array
            var networks = Array.isArray(d) ? d : (d.networks || []);
            if (networks.length === 0) {
                $("#wifi-networks").html('<p class="text-muted small">No stored networks.</p>');
                return;
            }
            var html = '<table class="table table-sm table-bordered">';
            html += '<thead><tr><th>SSID</th><th>Priority</th><th></th></tr></thead><tbody>';
            $.each(networks, function (i, n) {
                html += '<tr><td>' + n.ssid + '</td><td>' + n.priority + '</td>';
                html += '<td><button class="btn btn-danger btn-sm py-0" onclick="AlpacaApp.deleteWifi(' +
                    i + ')">Del</button></td></tr>';
            });
            html += '</tbody></table>';
            $("#wifi-networks").html(html);
        });
    }

    function scanWifi() {
        $("#wifi-scan").html('<p class="text-muted small">Scanning...</p>');
        // Kick off async scan, then poll for results
        api("GET", "/api/wifi/scan").done(function (d) {
            if (d.scanning) {
                // Scan in progress, poll until done
                var pollCount = 0;
                var pollInterval = setInterval(function () {
                    pollCount++;
                    if (pollCount > 20) { // max ~10s
                        clearInterval(pollInterval);
                        $("#wifi-scan").html('<p class="text-muted small">Scan timed out. Try again.</p>');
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
            $("#wifi-scan").html('<p class="text-muted small">No networks found.</p>');
            return;
        }
        var html = '<table class="table table-sm table-bordered">';
        html += '<thead><tr><th>SSID</th><th>RSSI</th><th>Enc</th><th></th></tr></thead><tbody>';
        $.each(networks, function (i, n) {
            html += '<tr><td>' + n.ssid + '</td><td>' + n.rssi + '</td><td>' +
                (n.open ? "Open" : "Yes") + '</td>';
            html += '<td><button class="btn btn-primary btn-sm py-0" onclick="$(\'#wifi-ssid\').val(\'' +
                n.ssid.replace(/'/g, "\\'") + '\')">Select</button></td></tr>';
        });
        html += '</tbody></table>';
        $("#wifi-scan").html(html);
    }

    function connectWifi() {
        var ssid = $("#wifi-ssid").val().trim();
        var pass = $("#wifi-pass").val();
        if (!ssid) { alert("Enter SSID"); return; }
        api("POST", "/api/wifi/connect", { ssid: ssid, password: pass }).done(function (d) {
            showAlert("#wifi-scan", "Connecting to " + ssid + "...", "success");
            setTimeout(function () { loadWifiStatus(); loadWifiNetworks(); }, 5000);
        }).fail(function () {
            showAlert("#wifi-scan", "Connect request failed", "danger");
        });
    }

    function deleteWifi(index) {
        api("POST", "/api/wifi/delete", { index: index }).done(function () {
            loadWifiNetworks();
        });
    }

    function startAP() {
        api("POST", "/api/wifi/ap").done(function () {
            showAlert("#wifi-scan", "AP mode started. Connect to the ESP32 AP.", "warning");
        });
    }

    /* ── DEVICES TAB (Alpaca jsonFormer) ─────────────────────── */

    function loadDevices() {
        api("GET", "/management/v1/configureddevices").done(function (d) {
            var devices = d.Value || [];
            var links = "";
            var firstId = null;
            $.each(devices, function (i, dev) {
                var id = "dev-" + dev.DeviceType + "-" + dev.DeviceNumber;
                if (i === 0) firstId = id;
                links += '<li class="nav-item"><a class="nav-link' + (i === 0 ? " active" : "") +
                    '" data-toggle="tab" href="#' + id + '">' +
                    dev.DeviceName + ' (' + dev.DeviceType + ')' + '</a></li>';
            });
            $("#device-links").html(links);

            var forms = "";
            $.each(devices, function (i, dev) {
                var id = "dev-" + dev.DeviceType + "-" + dev.DeviceNumber;
                forms += '<div class="tab-pane fade' + (i === 0 ? " show active" : "") +
                    '" id="' + id + '" data-device-type="' + dev.DeviceType +
                    '" data-device-number="' + dev.DeviceNumber + '">';
                forms += '<div class="jf-container"></div></div>';
            });
            $("#device-form-container").html(forms);

            // Load each device's jsonFormer form
            $.each(devices, function (i, dev) {
                var id = "dev-" + dev.DeviceType + "-" + dev.DeviceNumber;
                var url = "/api/v1/" + dev.DeviceType.toLowerCase() + "/" +
                    dev.DeviceNumber + "/jsondata";
                api("GET", url).done(function (schema) {
                    $("#" + id + " .jf-container").jsonFormer(schema);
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
            var data = pane.find(".jf-container").jsonFormer("value");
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
            $("#hw-sda").val(d.i2c_sda);
            $("#hw-scl").val(d.i2c_scl);
            $("#hw-bme-addr").val(d.bme280_addr ? "0x" + d.bme280_addr.toString(16).toUpperCase() : "");
            $("#hw-mlx-addr").val(d.mlx90614_addr ? "0x" + d.mlx90614_addr.toString(16).toUpperCase() : "");
            $("#hw-tsl-enabled").prop("checked", !!d.tsl2591_enabled);
            $("#hw-led").val(d.wifi_led_pin);
            $("#hw-interval").val(d.measure_interval_ms);
            $("#hw-apikey-state").text(d.api_key_set ? "set" : "not set");
            $("#hw-apikey").val("");
            $("#hw-apikey-clear").prop("checked", false);
        }).fail(function () {
            showAlert("#hw-form", "Failed to load hardware settings", "danger");
        });
    }

    function saveHardware() {
        var data = {
            hostname: $("#hw-hostname").val().trim(),
            i2c_sda: parseInt($("#hw-sda").val(), 10),
            i2c_scl: parseInt($("#hw-scl").val(), 10),
            bme280_addr: parseInt($("#hw-bme-addr").val(), 16),
            mlx90614_addr: parseInt($("#hw-mlx-addr").val(), 16),
            tsl2591_enabled: $("#hw-tsl-enabled").is(":checked"),
            wifi_led_pin: parseInt($("#hw-led").val(), 10),
            measure_interval_ms: parseInt($("#hw-interval").val(), 10)
        };
        var newKey = $("#hw-apikey").val();
        var clearKey = $("#hw-apikey-clear").is(":checked");
        if (clearKey) data.api_key = "";
        else if (newKey) data.api_key = newKey;
        api("POST", "/api/hardware", data).done(function () {
            if (clearKey) { storeApiKey(""); $("#api-key-local").val(""); }
            else if (newKey) { storeApiKey(newKey); $("#api-key-local").val(newKey); }
            showAlert("#hw-form", "Hardware settings saved. Reboot to apply I2C / sensor changes.", "success");
            loadHardware();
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
                html += '<h6>' + (labels[key] || key) + '</h6>';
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
            html += row("sf-trend-thresh", "Trend Threshold", d.trend_threshold);

            $("#safety-form").html(html);
        }).fail(function () {
            showAlert("#safety-form", "Failed to load safety settings", "danger");
        });
    }

    function row(id, label, val) {
        return '<div class="form-group row mb-1">' +
            '<label class="col-sm-4 col-form-label col-form-label-sm">' + label + '</label>' +
            '<div class="col-sm-8"><input type="number" step="any" class="form-control form-control-sm" id="' +
            id + '" value="' + (val !== undefined ? val : "") + '"></div></div>';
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

        api("POST", "/api/safety", data).done(function () {
            showAlert("#safety-form", "Safety settings saved", "success");
        }).fail(function (xhr) {
            showAlertText("#safety-form", errText(xhr, "Save failed"), "danger");
        });
    }

    /* ── DOME TAB ────────────────────────────────────────────── */

    var _domePollTimer = null;
    var _domeTxn = 1;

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
        $("#dome-state").text(name);
        $("#dome-reason").text(d.shutter_reason || "");
        $("#dome-drvname").text(d.driver_name || "");
        var faults = ["none", "overcurrent", "sense saturated", "unconfigured"];
        $("#dome-fault").text(faults[d.driver_fault] || "");
        $("#dome-cause").text(d.error_cause || "");
        $("#dome-effsafe").text(d.effective_safety || "");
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

    function _domeAlpacaPut(action) {
        var fd = new URLSearchParams();
        fd.append("ClientID", "1");
        fd.append("ClientTransactionID", String(_domeTxn++));
        return $.ajax({
            url: "/api/v1/dome/0/" + action,
            method: "PUT",
            data: fd.toString(),
            contentType: "application/x-www-form-urlencoded",
            timeout: 10000
        });
    }

    function domeOpen() {
        _domeAlpacaPut("openshutter").done(function (r) {
            if (r && r.ErrorNumber) {
                showAlert("#dome-form", "Open rejected: " + (r.ErrorMessage || "error"), "warning");
            } else {
                showAlert("#dome-form", "Open command sent", "success");
            }
            refreshDomeStatus();
        }).fail(function () {
            showAlert("#dome-form", "Open command failed", "danger");
        });
    }

    function domeClose() {
        _domeAlpacaPut("closeshutter").done(function () {
            showAlert("#dome-form", "Close command sent", "success");
            refreshDomeStatus();
        }).fail(function () {
            showAlert("#dome-form", "Close command failed", "danger");
        });
    }

    function domeAbort() {
        _domeAlpacaPut("abortslew").done(function () {
            showAlert("#dome-form", "Abort sent", "warning");
            refreshDomeStatus();
        }).fail(function () {
            showAlert("#dome-form", "Abort failed", "danger");
        });
    }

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
            $("#mqtt-pass").val(d.password || "");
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
            password: $("#mqtt-pass").val(),
            topic_prefix: $("#mqtt-topic").val().trim(),
            publish_interval_ms: parseInt($("#mqtt-interval").val(), 10)
        };
        api("POST", "/api/mqtt", data).done(function () {
            showAlert("#mqtt-form", "MQTT settings saved", "success");
        }).fail(function () {
            showAlert("#mqtt-form", "Save failed", "danger");
        });
    }

    /* ── OTA TAB ─────────────────────────────────────────────── */

    function loadVersion() {
        api("GET", "/api/ota/version").done(function (d) {
            $("#ota-version").text(d.version || "unknown");
        });
    }

    function uploadFirmware() {
        var fileInput = document.getElementById("ota-file");
        if (!fileInput.files.length) { alert("Select a .bin file first"); return; }

        var file = fileInput.files[0];
        if (!file.name.endsWith(".bin")) { alert("File must be a .bin firmware image"); return; }

        var formData = new FormData();
        formData.append("firmware", file);

        var $bar = $("#ota-progress-bar");
        var $progress = $bar.find(".progress-bar");
        $bar.show();
        $progress.css("width", "0%").text("0%");
        $("#ota-status").html("");

        $.ajax({
            url: "/api/ota/upload",
            type: "POST",
            data: formData,
            processData: false,
            contentType: false,
            timeout: 120000,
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
                showAlert("#ota-status", "Firmware uploaded. Rebooting...", "success");
                setTimeout(function () { location.reload(); }, 10000);
            },
            error: function (xhr) {
                var msg = "Upload failed";
                try { msg = JSON.parse(xhr.responseText).error || msg; } catch (e) { }
                showAlertText("#ota-status", msg, "danger");
            }
        });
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
                $("#api-key-msg").text("API key required or wrong - enter it above").css("color", "#ff8080");
            } else {
                showAlert("#backup-status", "Export failed (HTTP " + xhr.status + ")", "danger");
            }
        };
        xhr.onerror = function () { showAlert("#backup-status", "Export failed", "danger"); };
        xhr.send();
    }

    function importSettings() {
        var fileInput = document.getElementById("import-file");
        if (!fileInput.files.length) { alert("Select a JSON file first"); return; }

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
                    showAlert("#backup-status", "Settings imported successfully. Reboot recommended.", "success");
                } else {
                    showAlertText("#backup-status", "Import failed: " + (d.error || "unknown"), "danger");
                }
            }).fail(function () {
                showAlert("#backup-status", "Import request failed", "danger");
            });
        };
        reader.readAsText(fileInput.files[0]);
    }

    /* ── INIT ────────────────────────────────────────────────── */

    function init() {
        // Load default data for first visible tab
        refreshStatus();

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
        refreshDomeStatus: refreshDomeStatus,
        loadMqtt: loadMqtt,
        saveMqtt: saveMqtt,
        uploadFirmware: uploadFirmware,
        exportSettings: exportSettings,
        importSettings: importSettings,
        loadVersion: loadVersion
    };

})();

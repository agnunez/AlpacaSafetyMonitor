/*  I18N - English / Spanish switch for the setup UI.
 *  English source text is the dictionary key. Keys of the form "ctx::Text" give a word a
 *  context (the same English word can need different Spanish); without a match, or in
 *  English, the "ctx::" prefix is dropped.
 *  Static and dynamically inserted DOM text is translated by a MutationObserver; anything
 *  inside an element with data-no-i18n (device-provided data) is never touched.
 */
var I18N = (function () {
    "use strict";

    var STORE = "alpaca.lang";

    /* ── Spanish dictionary ──────────────────────────────────── */
    var ES = {
        // Header / API key
        "Alpaca ESP32 Setup": "Configuración de Alpaca ESP32",
        "Alpaca ESP32 Observatory Setup": "Configuración del observatorio Alpaca ESP32",
        "API key (this browser)": "Clave API (este navegador)",
        "only needed if a key is set on the device": "solo necesaria si el dispositivo tiene una clave",
        "Use": "Usar",
        "API key required or wrong - enter it above": "Clave API necesaria o incorrecta: introdúzcala arriba",
        "Too many failed attempts - authentication is locked for about 30 s": "Demasiados intentos fallidos: la autenticación está bloqueada unos 30 s",
        "Too many failed authentication attempts - wait about 30 s and retry": "Demasiados intentos de autenticación fallidos: espere unos 30 s y reintente",
        "key stored in this browser": "clave guardada en este navegador",
        "key cleared": "clave borrada",
        "No API key is configured: anyone on the network can change settings, flash firmware and operate the roof. Set one in the Hardware tab.": "No hay ninguna clave API configurada: cualquiera en la red puede cambiar ajustes, actualizar el firmware y manejar el techo. Defina una en la pestaña Hardware.",
        "Invalid stored values were replaced by defaults at boot: {list}. Review these settings.": "Valores guardados no válidos fueron sustituidos por los predeterminados al arrancar: {list}. Revise estos ajustes.",
        "The stored configuration could not be read and the defaults are in use. The damaged file was kept as /config.bad.json. Review all settings (or import a backup).": "No se pudo leer la configuración guardada y se están usando los valores predeterminados. El archivo dañado se conservó como /config.bad.json. Revise todos los ajustes (o importe una copia de seguridad).",
        "validation failed": "validación fallida",

        // Tabs
        "Status": "Estado",
        "WiFi": "WiFi",
        "Devices": "Dispositivos",
        "Hardware": "Hardware",
        "Safety": "Seguridad",
        "Dome": "Techo",
        "MQTT": "MQTT",
        "OTA": "OTA",
        "Backup": "Copia de seguridad",

        // Common buttons / words
        "Refresh": "Actualizar",
        "Save": "Guardar",
        "Update": "Aplicar",
        "Enable": "Activar",
        "Enabled": "Activado",
        "Yes": "Sí",
        "N/A": "N/D",
        "unknown": "desconocido",
        "Save failed": "Error al guardar",
        "Select": "Seleccionar",
        "Del": "Borrar",

        // Status tab
        "Sensor Status": "Estado de los sensores",
        "Safety State": "Estado de seguridad",
        "Sensor": "Sensor",
        "Health": "Estado",
        "Age": "Antigüedad",
        "Values": "Valores",
        "Effective safety": "Seguridad efectiva",
        "Verdict": "Veredicto",
        "State": "Estado",
        "SAFE": "Seguro",
        "UNSAFE": "Inseguro",
        "UNKNOWN": "Desconocido",
        "safe": "seguro",
        "unsafe": "inseguro",
        "OK": "OK",
        "DEGRADED": "Degradado",
        "FAILED": "Fallo",
        "STALE": "Obsoleto",
        "val={v}": "valor={v}",
        "Failed to load sensor data": "No se pudieron cargar los datos de los sensores",
        "Failed to load safety state": "No se pudo cargar el estado de seguridad",

        // WiFi tab
        "WiFi Status": "Estado del WiFi",
        "Stored Networks": "Redes guardadas",
        "Available Networks": "Redes disponibles",
        "Scan": "Buscar",
        "Add Network": "Añadir red",
        "SSID": "SSID",
        "Password": "Contraseña",
        "Connect & Save": "Conectar y guardar",
        "Start AP Mode": "Iniciar modo AP",
        "Mode": "Modo",
        "IP": "IP",
        "RSSI": "RSSI",
        "Priority": "Prioridad",
        "Enc": "Cifr.",
        "net::Open": "Abierta",
        "No stored networks.": "No hay redes guardadas.",
        "Scanning...": "Buscando...",
        "Scan timed out. Try again.": "La búsqueda agotó el tiempo. Inténtelo de nuevo.",
        "Scan failed": "Error en la búsqueda",
        "No networks found.": "No se encontraron redes.",
        "Enter SSID": "Introduzca el SSID",
        "Connecting to {ssid}...": "Conectando a {ssid}...",
        "Connect request failed": "Error en la solicitud de conexión",
        "Delete failed": "Error al borrar",
        "AP mode started. Connect to the ESP32 AP.": "Modo AP iniciado. Conéctese al AP del ESP32.",
        "Could not start AP mode": "No se pudo iniciar el modo AP",

        // Devices tab
        "Updated (not saved to flash)": "Aplicado (no guardado en la flash)",
        "Update failed": "Error al aplicar",
        "Saved to flash": "Guardado en la flash",

        // Devices tab: form labels (device JSON keys)
        "General": "General",
        "Name": "Nombre",
        "Description": "Descripción",
        "UID": "UID",
        "Configuration": "Configuración",
        "Safety Override": "Anulación de seguridad",
        "Ambient Temperature": "Temperatura ambiente",
        "Sky Temperature": "Temperatura del cielo",
        "Humidity": "Humedad",
        "Pressure": "Presión",
        "Dewpoint": "Punto de rocío",
        "Cloud Cover": "Nubosidad",
        "Sky Quality": "Calidad del cielo",
        "Sky Brightness": "Brillo del cielo",
        "BME280 Status": "Estado del BME280",
        "MLX90614 Status": "Estado del MLX90614",
        "TSL2591 Status": "Estado del TSL2591",
        "Time to Open": "Tiempo hasta abrir",
        "Time to Close": "Tiempo hasta cerrar",
        "Safety Monitor Status": "Estado del monitor de seguridad",
        "Shutter Status": "Estado del techo",
        "Endstop Open": "Final de carrera de apertura",
        "Endstop Closed": "Final de carrera de cierre",
        "Alarm": "Alarma",
        "NULL": "NULO",

        // Hardware tab
        "Hardware Configuration": "Configuración del hardware",
        "I2C pins / addresses, the NTP server and the measurement interval apply immediately; hostname and TSL2591 enable need a reboot.": "Los pines / direcciones I2C, el servidor NTP y el intervalo de medida se aplican de inmediato; el nombre de host y la activación del TSL2591 requieren reiniciar.",
        "Hostname": "Nombre de host",
        "NTP server": "Servidor NTP",
        "(empty = off; clock": "(vacío = desactivado; reloj",
        "synchronised": "sincronizado",
        "not synchronised": "no sincronizado",
        "I2C SDA Pin": "Pin I2C SDA",
        "I2C SCL Pin": "Pin I2C SCL",
        "BME280 Address (hex)": "Dirección del BME280 (hex)",
        "MLX90614 Address (hex)": "Dirección del MLX90614 (hex)",
        "TSL2591 SQM sensor (0x29)": "Sensor SQM TSL2591 (0x29)",
        "Enabled (reboot required)": "Activado (requiere reiniciar)",
        "WiFi LED Pin": "Pin del LED WiFi",
        "Measure Interval (ms)": "Intervalo de medida (ms)",
        "SQM calibration offset (mag/arcsec²)": "Corrección de calibración SQM (mag/arcsec²)",
        "Setup AP password": "Contraseña del AP de configuración",
        "leave empty to keep current": "déjelo vacío para conservar la actual",
        "Open setup AP (no password)": "AP de configuración abierto (sin contraseña)",
        "8..63 characters. Applies the next time the setup access point starts.": "De 8 a 63 caracteres. Se aplica la próxima vez que se inicie el punto de acceso de configuración.",
        "API key": "Clave API",
        "set": "definida",
        "not set": "no definida",
        "open AP": "AP abierto",
        "Clear API key (disable protection)": "Borrar la clave API (desactivar la protección)",
        "Max 32 characters. Protects all configuration changes, OTA and settings export/import.": "Máximo 32 caracteres. Protege todos los cambios de configuración, la OTA y la exportación/importación de ajustes.",
        "Failed to load hardware settings": "No se pudieron cargar los ajustes de hardware",
        "Hardware settings saved. Reboot required for hostname / TSL2591 changes.": "Ajustes de hardware guardados. Hay que reiniciar para aplicar los cambios de nombre de host / TSL2591.",
        "Hardware settings saved.": "Ajustes de hardware guardados.",

        // Safety tab
        "Safety Thresholds": "Umbrales de seguridad",
        "Hysteresis: arm = safe threshold, disarm = unsafe threshold": "Histéresis: armado = umbral seguro, desarmado = umbral inseguro",
        "Ambient Temp": "Temp. ambiente",
        "Sky Temp": "Temp. del cielo",
        "Dew Margin": "Margen de rocío",
        "Veto": "Veto",
        "Unsafe on this metric alone forces UNSAFE": "Inseguro solo en esta métrica fuerza INSEGURO",
        "Arm (safe)": "Armado (seguro)",
        "Disarm (unsafe)": "Desarmado (inseguro)",
        "Weight": "Peso",
        "Delay to Open (s)": "Retardo de apertura (s)",
        "Delay to Close (s)": "Retardo de cierre (s)",
        "Trend Window (s)": "Ventana de tendencia (s)",
        "Humidity trend threshold (%RH/min)": "Umbral de tendencia de humedad (%HR/min)",
        "Sky temperature trend threshold (°C/min)": "Umbral de tendencia de temperatura del cielo (°C/min)",
        "Sensor stale limit, minimum (ms)": "Límite de datos obsoletos del sensor, mínimo (ms)",
        "Sensor stale limit, x measure interval": "Límite de datos obsoletos del sensor, x intervalo de medida",
        "Failed to load safety settings": "No se pudieron cargar los ajustes de seguridad",
        "Safety settings saved": "Ajustes de seguridad guardados",

        // Dome tab
        "Dome (Roll-Off Roof) Configuration": "Configuración del techo corredizo (Dome)",
        "Driver type and pin changes require a reboot to take effect. Timing values are hot-reloadable.": "Los cambios de tipo de driver y de pines requieren reiniciar para aplicarse. Los tiempos se recargan en caliente.",
        "Live Status": "Estado en directo",
        "Shutter:": "Techo:",
        "Endstop Open:": "Final de carrera de apertura:",
        "Endstop Closed:": "Final de carrera de cierre:",
        "Reason:": "Motivo:",
        "Driver:": "Driver:",
        "Fault:": "Fallo:",
        "Error cause:": "Causa del error:",
        "Effective safety:": "Seguridad efectiva:",
        "(age": "(antigüedad",
        "ms)": "ms)",
        "ALARM:": "ALARMA:",
        "Open": "Abrir",
        "Close": "Cerrar",
        "Abort": "Abortar",
        "Clear error": "Borrar error",
        "state::Open": "Abierto",
        "state::Closed": "Cerrado",
        "state::Opening": "Abriendo",
        "state::Closing": "Cerrando",
        "state::Error": "Error",
        "state::Unknown": "Desconocido",
        "none": "ninguno",
        "overcurrent": "sobrecorriente",
        "sense saturated": "sensor saturado",
        "unconfigured": "sin configurar",
        "TRIGGERED": "ACTIVADO",
        "open": "abierto",
        "Driver": "Driver",
        "Driver type": "Tipo de driver",
        "None (unconfigured)": "Ninguno (sin configurar)",
        "H-bridge (BTS7960 / IBT-2, DC motor)": "Puente H (BTS7960 / IBT-2, motor DC)",
        "Gate kit (one level input)": "Kit de portón (una entrada de nivel)",
        "I confirm changing the driver type (roof must be idle; applies after reboot)": "Confirmo el cambio del tipo de driver (el techo debe estar parado; se aplica tras reiniciar)",
        "H-bridge (BTS7960)": "Puente H (BTS7960)",
        "RPWM pin (open)": "Pin RPWM (abrir)",
        "LPWM pin (close)": "Pin LPWM (cerrar)",
        "EN pin (R_EN + L_EN)": "Pin EN (R_EN + L_EN)",
        "R_IS pin (ADC1, -1 = off)": "Pin R_IS (ADC1, -1 = desactivado)",
        "L_IS pin (ADC1, -1 = off)": "Pin L_IS (ADC1, -1 = desactivado)",
        "PWM frequency (Hz)": "Frecuencia PWM (Hz)",
        "Ramp time (ms)": "Tiempo de rampa (ms)",
        "Max duty (%)": "Ciclo de trabajo máx. (%)",
        "Overcurrent (ADC raw, 0 = off)": "Sobrecorriente (ADC bruto, 0 = desactivado)",
        "Current blanking (ms)": "Enmascaramiento de corriente (ms)",
        "Gate kit": "Kit de portón",
        "Gate output pin": "Pin de salida del portón",
        "Output polarity": "Polaridad de la salida",
        "Active LOW (ON = pin LOW)": "Activo en BAJO (ON = pin en BAJO)",
        "Endstops": "Finales de carrera",
        "Endstop Open Pin": "Pin del final de carrera de apertura",
        "Endstop Close Pin": "Pin del final de carrera de cierre",
        "Endstop Active Low": "Final de carrera activo en bajo",
        "Endstop input active LOW (tick only for NO switches to GND; leave unticked for the recommended NC wiring: HIGH = limit reached)": "Entrada de final de carrera activa en BAJO (márquela solo para interruptores NA a GND; déjela sin marcar para el cableado NC recomendado: ALTO = límite alcanzado)",
        "Local buttons (-1 = disabled)": "Botones locales (-1 = desactivado)",
        "Open button pin": "Pin del botón de abrir",
        "Close button pin": "Pin del botón de cerrar",
        "STOP button pin (wired NC)": "Pin del botón STOP (cableado NC)",
        "Beacon / buzzer (-1 = disabled)": "Baliza / zumbador (-1 = desactivado)",
        "Beacon pin": "Pin de la baliza",
        "Beacon polarity": "Polaridad de la baliza",
        "Active HIGH": "Activo en ALTO",
        "Timing (ms)": "Tiempos (ms)",
        "Move Timeout": "Tiempo máximo de movimiento",
        "Reversal Dead-time": "Tiempo muerto de inversión",
        "Input Debounce": "Antirrebote de entradas",
        "Retry Pause": "Pausa entre reintentos",
        "Pre-move warning": "Aviso previo al movimiento",
        "Min travel time (plausibility)": "Tiempo mínimo de recorrido (plausibilidad)",
        "Start endstop release time (plausibility)": "Tiempo de liberación del final de carrera inicial (plausibilidad)",
        "Safety override expiry (s)": "Caducidad de la anulación de seguridad (s)",
        "Safety verdict stale after (ms)": "Veredicto de seguridad obsoleto tras (ms)",
        "Boot grace, no auto action (ms)": "Gracia de arranque, sin acción automática (ms)",
        "Supervisor retry backoff (ms)": "Espera entre reintentos del supervisor (ms)",
        "Supervisor max close attempts": "Máx. intentos de cierre del supervisor",
        "Allow open while UNSAFE (RAM only, expires automatically)": "Permitir abrir en estado INSEGURO (solo en RAM, caduca automáticamente)",
        "Failed to load dome settings": "No se pudieron cargar los ajustes del techo",
        "Dome settings saved. Reboot required for driver / pin changes to take effect.": "Ajustes del techo guardados. Hay que reiniciar para aplicar los cambios de driver / pines.",
        "Dome settings saved": "Ajustes del techo guardados",
        "Command failed": "Error en el comando",
        "Open command sent": "Comando de apertura enviado",
        "Close command sent": "Comando de cierre enviado",
        "Abort sent": "Aborto enviado",
        "Error cleared": "Error borrado",

        // MQTT tab
        "MQTT Notifications": "Notificaciones MQTT",
        "Enable MQTT": "Activar MQTT",
        "Broker Host": "Servidor del broker",
        "Port": "Puerto",
        "Username": "Usuario",
        "Clear stored password (": "Borrar la contraseña guardada (",
        "password set": "contraseña definida",
        "no password": "sin contraseña",
        "Topic Prefix": "Prefijo de tema",
        "Publish Interval (ms)": "Intervalo de publicación (ms)",
        "Failed to load MQTT settings": "No se pudieron cargar los ajustes MQTT",
        "MQTT settings saved": "Ajustes MQTT guardados",

        // OTA tab
        "Firmware Update": "Actualización del firmware",
        "Current Version:": "Versión actual:",
        "loading...": "cargando...",
        "Refused while the roof is moving. The device reboots after a successful update. The API key (if set) is required.": "Se rechaza mientras el techo se mueve. El dispositivo se reinicia tras una actualización correcta. Se requiere la clave API (si está definida).",
        "Firmware image (firmware.bin)": "Imagen del firmware (firmware.bin)",
        "MD5 of the image (optional, 32 hex characters)": "MD5 de la imagen (opcional, 32 caracteres hexadecimales)",
        "optional": "opcional",
        "Upload & Flash firmware": "Subir y grabar el firmware",
        "Filesystem Update": "Actualización del sistema de archivos",
        "Replacing the filesystem image (spiffs.bin) keeps your settings:": "Reemplazar la imagen del sistema de archivos (spiffs.bin) conserva sus ajustes:",
        "and the Alpaca device names are saved before and restored after the update. WiFi networks, API key, passwords and the dome identity live in NVS and are not touched. Exporting a backup first is still recommended.": "y los nombres de los dispositivos Alpaca se guardan antes y se restauran después de la actualización. Las redes WiFi, la clave API, las contraseñas y la identidad del techo (Dome) están en NVS y no se tocan. Aun así se recomienda exportar antes una copia de seguridad.",
        "Filesystem image (spiffs.bin)": "Imagen del sistema de archivos (spiffs.bin)",
        "Upload & Flash filesystem": "Subir y grabar el sistema de archivos",
        "Select a .bin file first": "Seleccione primero un archivo .bin",
        "File must be a .bin image": "El archivo debe ser una imagen .bin",
        "MD5 must be 32 hex characters (or empty)": "El MD5 debe tener 32 caracteres hexadecimales (o estar vacío)",
        "The filesystem image is replaced. Settings (config.json, Alpaca names) are preserved and restored automatically; WiFi, API key and passwords are in NVS. Continue?": "Se reemplaza la imagen del sistema de archivos. Los ajustes (config.json, nombres Alpaca) se conservan y se restauran automáticamente; el WiFi, la clave API y las contraseñas están en NVS. ¿Continuar?",
        "Firmware uploaded. Rebooting...": "Firmware subido. Reiniciando...",
        "Filesystem image uploaded. Rebooting...": "Imagen del sistema de archivos subida. Reiniciando...",
        "Upload failed": "Error en la subida",
        "Refused (roof moving or another update running)": "Rechazado (el techo se mueve o hay otra actualización en curso)",

        // Backup tab
        "Settings Backup & Restore": "Copia de seguridad y restauración de ajustes",
        "Export all settings (hardware, safety, dome, MQTT, WiFi network names) as a JSON file. Secrets (WiFi passwords, MQTT password, API key, AP password) are": "Exporta todos los ajustes (hardware, seguridad, techo, MQTT, nombres de redes WiFi) como archivo JSON. Los secretos (contraseñas WiFi, contraseña MQTT, clave API, contraseña del AP)",
        "not": "no",
        "included; stored values are kept on import unless the file provides new ones.": "se incluyen; los valores guardados se conservan al importar salvo que el archivo aporte otros nuevos.",
        "Export Settings": "Exportar ajustes",
        "Import settings from a previously exported JSON file.": "Importa ajustes desde un archivo JSON exportado anteriormente.",
        "Import Settings": "Importar ajustes",
        "Export failed (HTTP {code})": "Error al exportar (HTTP {code})",
        "Export failed": "Error al exportar",
        "Select a JSON file first": "Seleccione primero un archivo JSON",
        "Invalid JSON file": "Archivo JSON no válido",
        "Settings imported. Reboot required for pin / driver / hostname changes.": "Ajustes importados. Hay que reiniciar para aplicar los cambios de pines / driver / nombre de host.",
        "Settings imported successfully.": "Ajustes importados correctamente.",
        "Import failed: {err}": "Error al importar: {err}",
        "Import rejected (nothing was applied): {err}": "Importación rechazada (no se aplicó nada): {err}",
        "request failed": "solicitud fallida"
    };

    /* ── state ───────────────────────────────────────────────── */

    function has(o, k) { return Object.prototype.hasOwnProperty.call(o, k); }

    function storedLang() {
        try {
            var v = window.localStorage.getItem(STORE);
            return (v === "en" || v === "es") ? v : null;
        } catch (e) { return null; }
    }

    function initialLang() {
        var s = storedLang();
        if (s) return s;
        var nl = "";
        try { nl = String(navigator.language || navigator.userLanguage || ""); } catch (e) { }
        return /^es/i.test(nl) ? "es" : "en";
    }

    var api = { lang: initialLang(), dict: ES, onChange: null };

    function fill(s, vars) {
        if (!vars) return s;
        return s.replace(/\{(\w+)\}/g, function (m, k) { return has(vars, k) ? String(vars[k]) : m; });
    }

    api.t = function (text, vars) {
        text = String(text === undefined || text === null ? "" : text);
        var out = text;
        if (api.lang === "es" && has(ES, text)) out = ES[text];
        else out = text.replace(/^[a-z]+::/, "");
        return fill(out, vars);
    };

    /* ── DOM translation ─────────────────────────────────────── */

    var SKIP = { SCRIPT: 1, STYLE: 1, TEXTAREA: 1, NOSCRIPT: 1 };
    var ATTRS = ["placeholder", "title", "aria-label"];
    var textState = new WeakMap();   // text node -> {orig, tr}
    var attrState = new WeakMap();   // element   -> {attr: {orig, tr}}
    var observer = null;

    function norm(s) { return s.replace(/\s+/g, " ").trim(); }

    function blocked(el) {
        return !!(el && el.closest && el.closest("[data-no-i18n]"));
    }

    function doText(n) {
        var v = n.nodeValue, st = textState.get(n);
        if (api.lang === "es") {
            if (st && norm(v) === st.tr) return;
            var m = /^(\s*)([\s\S]*?)(\s*)$/.exec(v);
            if (!m || !m[2]) return;
            var key = norm(m[2]);
            if (!has(ES, key)) { if (st) textState.delete(n); return; }
            var tr = ES[key];
            n.nodeValue = m[1] + tr + m[3];
            textState.set(n, { orig: v, tr: tr });
        } else if (st) {
            if (norm(v) === st.tr) n.nodeValue = st.orig;
            textState.delete(n);
        }
    }

    function doAttr(el, name) {
        if (name === "value" && !(el.nodeName === "INPUT" && /^(button|submit)$/i.test(el.getAttribute("type") || ""))) return;
        var v = el.getAttribute(name);
        if (v === null) return;
        var map = attrState.get(el), st = map && map[name];
        if (api.lang === "es") {
            if (st && v === st.tr) return;
            var key = norm(v);
            if (!has(ES, key)) { if (st) delete map[name]; return; }
            if (!map) { map = {}; attrState.set(el, map); }
            map[name] = { orig: v, tr: ES[key] };
            el.setAttribute(name, ES[key]);
        } else if (st) {
            if (v === st.tr) el.setAttribute(name, st.orig);
            delete map[name];
        }
    }

    function walk(node) {
        if (node.nodeType === 3) { doText(node); return; }
        if (node.nodeType !== 1) return;
        if (SKIP[node.nodeName] || node.hasAttribute("data-no-i18n")) return;
        for (var i = 0; i < ATTRS.length; i++) doAttr(node, ATTRS[i]);
        doAttr(node, "value");
        var kids = Array.prototype.slice.call(node.childNodes);
        for (var j = 0; j < kids.length; j++) walk(kids[j]);
    }

    // Translates root (Spanish) or restores its original English text (English)
    api.translate = function (root) {
        root = root || document.body;
        if (!root) return;
        var p = root.nodeType === 1 ? root.parentNode : root.parentNode;
        if (p && p.nodeType === 1 && blocked(p)) return;
        walk(root);
        if (observer) observer.takeRecords();
    };

    function onMutations(muts) {
        if (api.lang !== "es") return;
        for (var i = 0; i < muts.length; i++) {
            var m = muts[i];
            if (m.type === "childList") {
                for (var j = 0; j < m.addedNodes.length; j++) api.translate(m.addedNodes[j]);
            } else if (m.type === "characterData") {
                if (m.target.parentNode && !blocked(m.target.parentNode)) doText(m.target);
            } else if (m.type === "attributes") {
                var el = m.target;
                if (!blocked(el) && !SKIP[el.nodeName]) doAttr(el, m.attributeName);
            }
        }
        observer.takeRecords();
    }

    function updateSwitch() {
        var b = document.querySelectorAll("#lang-switch [data-lang]");
        for (var i = 0; i < b.length; i++) {
            var on = b[i].getAttribute("data-lang") === api.lang;
            b[i].classList.toggle("active", on);
            b[i].setAttribute("aria-pressed", on ? "true" : "false");
        }
    }

    var EN_TITLE = null;

    api.setLang = function (lang, noStore) {
        if (lang !== "en" && lang !== "es") return;
        api.lang = lang;
        if (!noStore) { try { window.localStorage.setItem(STORE, lang); } catch (e) { } }
        document.documentElement.setAttribute("lang", lang);
        if (EN_TITLE === null) EN_TITLE = document.title;
        document.title = lang === "es" && has(ES, EN_TITLE) ? ES[EN_TITLE] : EN_TITLE;
        if (document.body) api.translate(document.body);
        updateSwitch();
        if (typeof api.onChange === "function") { try { api.onChange(lang); } catch (e) { } }
    };

    function start() {
        observer = new MutationObserver(onMutations);
        observer.observe(document.body, {
            childList: true, subtree: true, characterData: true,
            attributes: true, attributeFilter: ["placeholder", "title", "aria-label", "value"]
        });
        document.addEventListener("click", function (e) {
            var t = e.target;
            while (t && t !== document && !(t.getAttribute && t.getAttribute("data-lang") && t.closest("#lang-switch"))) t = t.parentNode;
            if (t && t !== document) api.setLang(t.getAttribute("data-lang"));
        });
        api.setLang(api.lang, true);
    }

    if (document.readyState === "loading") document.addEventListener("DOMContentLoaded", start);
    else start();

    return api;
})();

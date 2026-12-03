# Monitor de Seguridad Alpaca ESP32 para Observatorio

## Manual de Usuario v2.1.2

---

## Indice

1. [Introduccion](#1-introduccion)
2. [Lista de Materiales](#2-lista-de-materiales)
3. [Conexiones de Hardware](#3-conexiones-de-hardware)
4. [Flasheo del Firmware](#4-flasheo-del-firmware)
5. [Primer Arranque y Portal Cautivo](#5-primer-arranque-y-portal-cautivo)
6. [Interfaz Web de Configuracion](#6-interfaz-web-de-configuracion)
7. [Logica de Seguridad y Control del Techo](#7-logica-de-seguridad-y-control-del-techo)
8. [Integracion ASCOM Alpaca](#8-integracion-ascom-alpaca)
9. [MQTT - Notificaciones Remotas](#9-mqtt---notificaciones-remotas)
10. [Actualizacion de Firmware por OTA](#10-actualizacion-de-firmware-por-ota)
11. [Respaldo y Restauracion](#11-respaldo-y-restauracion)
12. [Solucion de Problemas](#12-solucion-de-problemas)
13. [Referencia de la API REST](#13-referencia-de-la-api-rest)
14. [Especificaciones Tecnicas](#14-especificaciones-tecnicas)
15. [Glosario](#15-glosario)
16. [Migracion desde la v2.0](#16-migracion-desde-la-v20)
17. [Historial de Versiones](#17-historial-de-versiones)

---

## 1. Introduccion

### 1.1 Que es este proyecto

Este proyecto es un **monitor de seguridad y controlador de techo corredizo (roll-off roof) para observatorios astronomicos** basado en el microcontrolador ESP32. Implementa el protocolo **ASCOM Alpaca**, lo que permite que cualquier software de astronomia compatible (N.I.N.A., SGPro, ACP, etc.) pueda consultar las condiciones meteorologicas y el estado de seguridad del observatorio, y abrir o cerrar el techo, a traves de la red WiFi local.

El dispositivo lee sensores ambientales, evalua si las condiciones son seguras para observar y controla el motor del techo: abre y cierra el techo bajo orden del software de astronomia o de los pulsadores locales, y **cierra el techo automaticamente cuando las condiciones dejan de ser seguras**.

No se requiere programacion. El firmware se distribuye como archivos binarios precompilados listos para grabar con una herramienta gratuita de Windows.
El proyecto original fue desarrollado a raíz de la aparición de la especificación de Alpaca, cuyos ejemplos aparecían en Python para un entorno raspberry, y fue pionero en convertir el protocolo para que pudiera ser compilado den C++ de un ESP32. Esa version aun está disponible en:
[GitHub - agnunez/AlpacaSafetyMonitor: Ascom Alpaca driver for a SafetyMonitor coded enterely in a ESP32 using Wifi form any platform](https://github.com/agnunez/AlpacaSafetyMonitor)
Esta nueva versión se distribuye sólo en binarios en el canal @AstroRastro de Telegram ya que las IA usan el codigo fuente de repositorios como el anterior, sin dar ningun tipo de referencia a su autoría ni a sus licencias de codigo abierto. Para cualquier duda o soporte, acudan a dicho canal de Telegram (@agnuca 2026)

> **ADVERTENCIA DE SEGURIDAD**: este manual describe cableado de baja tension (12 V DC) con **circuitos de ejemplo** que debe verificar contra las hojas de datos de sus propios modulos. **El cableado de red electrica (230 V) no esta cubierto**: cualquier conexion a la red (entrada de la fuente de alimentacion, alimentacion del kit de puerta) debe hacerla una persona cualificada segun la normativa local. Un techo motorizado puede causar danos graves a personas y equipos: siga el checklist de la seccion 3.14 antes de dejar el equipo en funcionamiento.

### 1.2 Que puede hacer

- **Monitorizar condiciones ambientales**: temperatura, humedad relativa, presion atmosferica, punto de rocio (sensor BME280)
- **Medir temperatura del cielo por infrarrojo**: temperatura del cielo y cobertura nubosa estimada (sensor MLX90614)
- **Medir brillo y calidad del cielo (opcional)**: SkyBrightness (lux) y SkyQuality (SQM, mag/arcsec2) con un sensor TSL2591
- **Evaluar seguridad automaticamente**: logica de 4 estados con histeresis, pesos configurables, **veto** por metrica y analisis de tendencias. Un sensor fallido u obsoleto cuenta como inseguro
- **Controlar el techo**: dos tipos de motor intercambiables: **puente H BTS7960 (IBT-2) con motor DC de 12 V** o **kit de motor de puerta/garaje** con una unica entrada de nivel (ON = abrir, OFF = cerrar). Finales de carrera, pulsadores locales ABRIR / CERRAR / PARO y baliza de aviso
- **Supervisor del techo**: cierre automatico por nivel cuando el estado no es seguro, con reintentos, alarma (baliza + MQTT) y vigilancia de coherencia de los finales de carrera
- **Interfaz web completa**: 9 pestanas de configuracion accesibles desde cualquier navegador
- **Portal cautivo WiFi**: configuracion inicial sin necesidad de conocer la IP; hasta 3 redes WiFi con reconexion automatica
- **ASCOM Alpaca**: tres dispositivos detectables por UDP: SafetyMonitor, Dome (techo) y ObservingConditions
- **MQTT**: notificaciones remotas de seguridad, estado del techo y sensores, con "ultima voluntad" (online/offline)
- **Seguridad de acceso**: clave de API opcional para cualquier cambio de configuracion, OTA y exportacion/importacion, con bloqueo temporal tras intentos fallidos
- **Actualizacion OTA**: actualizar el firmware (que incluye la interfaz web) por WiFi sin cable USB
- **Respaldo/restauracion**: exportar e importar la configuracion como archivo JSON (sin secretos)

### 1.3 Arquitectura general del sistema

```
  ┌─────────────┐     I2C     ┌───────────────┐     WiFi     ┌─────────────────┐
  │   BME280    │────────────>│               │<────────────>│  PC con N.I.N.A │
  │ (temp/hum/  │             │   ESP32       │              │  SGPro, ACP...  │
  │  pres/rocio)│             │               │              └─────────────────┘
  └─────────────┘             │  Firmware     │
                              │  Alpaca v2.1  │     WiFi     ┌─────────────────┐
  ┌─────────────┐     I2C     │               │<────────────>│  Navegador Web  │
  │  MLX90614   │────────────>│               │              │  (configuracion)│
  │ (temp cielo/│             │               │              └─────────────────┘
  │  nubes)     │             │               │
  └─────────────┘             │               │     WiFi     ┌─────────────────┐
  ┌─────────────┐     I2C     │               │<────────────>│  Broker MQTT    │
  │  TSL2591    │────────────>│               │              │  (opcional)     │
  │ (SQM, opc.) │             │               │              └─────────────────┘
  └─────────────┘             │               │
                              │               │     GPIO     ┌─────────────────┐
  ┌─────────────┐   GPIO      │               │─────────────>│ Puente H BTS7960│
  │ Finales de  │────────────>│               │   o nivel    │ o kit de puerta │
  │ carrera,    │             │               │              │ (motor techo)   │
  │ pulsadores  │             │               │     GPIO     ┌─────────────────┐
  └─────────────┘             └───────────────┘─────────────>│ Baliza / LED    │
                                                             └─────────────────┘
```

**Flujo de datos interno:**

1. Los sensores se leen cada 5 segundos (configurable) y cada lectura lleva su marca de tiempo
2. `SafetyEngine` evalua las condiciones y gestiona la maquina de estados de seguridad
3. El **supervisor del techo** (una tarea independiente del ESP32) combina el veredicto de seguridad con el estado del techo y decide si hay que cerrar
4. La maquina de estados del techo maneja el motor (puente H o kit de puerta), los finales de carrera, los pulsadores y la baliza
5. Los dispositivos Alpaca (SafetyMonitor, Dome, ObservingConditions) exponen todo por red
6. Opcionalmente, `MqttClient` publica notificaciones al broker MQTT

### 1.4 Requisitos previos

- **No se necesita programar.** El firmware viene precompilado.
- Conocimientos basicos de electronica: cableado de 12 V DC, identificar pines, usar un multimetro
- Un **PC con Windows** (7/10/11) para grabar el firmware
- Una **red WiFi de 2.4 GHz** (el ESP32 no soporta 5 GHz)
- Un **navegador web** moderno (Chrome, Firefox, Edge)

---

## 2. Lista de Materiales

Las cantidades de esta lista son **orientativas**. Compruebe siempre los valores contra las hojas de datos de sus modulos. La columna "Variante" indica si la pieza es necesaria en las dos variantes de motor (ver seccion 3.1), solo con puente H, solo con kit de puerta, u opcional.

### 2.1 Componentes electronicos

| Cant. | Componente | Variante |
| ----- | ---------- | -------- |
| 1 | ESP32 DevKit V1 (30 pines, DOIT o ESP32-WROOM-32 generico con chip USB-serial CP210x o CH340) | ambas |
| 1 | Fuente de alimentacion 12 V DC, dimensionada para el motor mas 2 A | ambas |
| 1 | Convertidor reductor (buck) 12 V a 5 V, >= 2 A (LM2596 / MP1584) | ambas |
| 1 | Fusible principal F1 con portafusibles | ambas |
| 1 | Modulo IBT-2 (BTS7960) | puente H |
| 1 | Fusible del motor F2 (10-15 A, accion lenta) con portafusibles | puente H |
| 1 | Motorreductor DC de 12 V | puente H |
| 1 | Seta de emergencia con enclavamiento, contacto NC | ambas |
| 2 | Finales de carrera NC de sobrerrecorrido (para la corriente del motor) | puente H |
| 2 | Diodos de potencia 6A10 | puente H |
| 2 | Diodos de proteccion BAT54S (o Zener de 3.3 V) | puente H |
| 1 | Modulo rele de 5 V con optoacoplador, activo en nivel BAJO, 1 (o 2) canales | kit de puerta |
| 1 | Kit de puerta/garaje con entrada de nivel | kit de puerta |
| 2 | Microinterruptores NC estancos (finales de carrera / endstops) | ambas |
| 2 | Pulsadores NO (ABRIR, CERRAR) | ambas |
| 1 | Pulsador NC (PARO) | ambas |
| 1 | Baliza o zumbador de 12 V | ambas |
| 1 | MOSFET N: AO3400 o IRLZ44N | ambas |
| 1 | Diodo 1N4007 (proteccion contra contracorriente) | ambas |
| 1 | LED (estado WiFi) | ambas |
| 1 | Modulo BME280 (3.3 V). **Importante**: BME280 (con H de humidity), NO el BMP280 | ambas |
| 1 | Modulo MLX90614: version de 3 V o breakout regulado a 3.3 V (por ejemplo GY-906) | ambas |
| 1 | Modulo TSL2591 + ventana de vidrio / filtro IR-cut | opcional |
| 1 | P82B715 o par trenzado apantallado (I2C largo) | opcional |

### 2.2 Resistencias, condensadores y cables

| Cant. | Componente | Variante |
| ----- | ---------- | -------- |
| 6 (+1) | Resistencias de 10 kOhm: pull-ups de 2 finales de carrera, 2 pulsadores y PARO; +1 pull-down de EN (puente H) o pull-up de IN del rele (kit de puerta) | ambas |
| 2 (+4) | Resistencias de 1 kOhm: serie de los 2 finales de carrera; el puente H anade 2 R_IS y 2 serie de IS | ambas (+4 puente H) |
| 2 | Resistencias de 4.7 kOhm (pull-ups I2C) | ambas |
| 3 | Resistencias de 220 Ohm, 330 Ohm y 100 kOhm (una de cada) | ambas |
| 4 (+2) | Condensadores de 100 nF: 2 finales de carrera + 2 pulsadores; el puente H anade 2 para IS | ambas (+2 puente H) |
| - | Cable de 1.5-2.5 mm2 (motor), 0.25-0.75 mm2 (senales), par apantallado, bornas, caja estanca IP65, prensaestopas | ambas |
| 1 | Cable micro-USB **con datos** (algunos cables solo cargan) | ambas |

### 2.3 Herramientas necesarias

| Herramienta | Obligatoria | Notas |
| ----------- | ----------- | ----- |
| PC con Windows | Si | Para grabar el firmware y acceder a la web |
| Multimetro | **Si** | Imprescindible para el checklist de la seccion 3.14 |
| Soldador de estano | Recomendado | Para los modulos y los componentes de las redes de entrada |
| Pinza amperimetrica | Recomendada | Para medir la corriente real del motor y ajustar el limite (seccion 3.8) |
| Destornillador pequeno | Opcional | Bornas de tornillo |

### 2.4 Donde comprar (orientativo)

- **AliExpress / Banggood**: precio mas bajo, envio lento (2-4 semanas)
- **Amazon**: precio medio, envio rapido
- **Tiendas de electronica locales**: disponibilidad inmediata

Buscar por los nombres exactos: "ESP32 DevKit V1", "BME280 I2C module", "GY-906 MLX90614", "IBT-2 BTS7960 module", "5V relay module optocoupler", "TSL2591 module".

---

## 3. Conexiones de Hardware

> **Circuito de ejemplo - verifique contra las hojas de datos de sus placas. El cableado de red electrica no esta cubierto.** Esta seccion describe solo cableado de baja tension (12 V DC). Es la version en castellano de la referencia de hardware del proyecto (`docs/hardware/HARDWARE.md`), que es la referencia autoritativa.

### 3.1 Elegir la variante de motor

El firmware maneja el techo con uno de dos "drivers" intercambiables, que se elige en la pestana **Dome** (`driver_type`). Ambas variantes usan los mismos finales de carrera, pulsadores, baliza, LED y sensores I2C.

| Variante | Esquema | `driver_type` |
| -------- | ------- | ------------- |
| Puente H BTS7960 (IBT-2) con motorreductor DC directo | [wiring-hbridge.svg](docs/hardware/wiring-hbridge.svg) | 1 (H-bridge) |
| Kit comercial de puerta/garaje con una entrada de nivel | [wiring-gate.svg](docs/hardware/wiring-gate.svg) | 2 (Gate kit) |

Con `driver_type = 0` (valor de fabrica) el techo esta **sin configurar**: el monitor de seguridad y los sensores funcionan, pero el techo no se mueve (estado Error, causa "unconfigured").

| | Puente H (BTS7960 / IBT-2) | Kit de puerta / garaje |
| - | -------------------------- | ---------------------- |
| Control del motor | Firmware: rampa PWM, sentido, parada en cualquier punto | El kit: el ESP32 solo da un nivel "abrir" / "cerrar" |
| Parar a mitad de recorrido | Si | **No** |
| Medida de corriente / parada por sobrecorriente | Si (pines IS, `hb_overcurrent_raw`) | Deteccion de fuerza/obstaculos del propio kit |
| Seguridad de obstaculos / fotocelulas | Debe anadirla usted | Incluida en el kit |
| Finales de carrera | Usted cablea finales de carrera + sobrerrecorrido | Los del kit, mas nuestros finales NC para realimentacion |
| Motor | Cualquier motor DC de 12 V dentro de los limites del BTS7960 (unos 43 A de pico, use disipador/ventilador) | El que maneje el kit |
| Reinicio / perdida de alimentacion | EN a nivel bajo, el motor se para, el techo se queda donde esta | El rele se suelta y **el kit cierra el techo** (fail-safe) |
| Esfuerzo | Mas cableado, mas que verificar | Muy poco cableado, pero kit alimentado de la red |
| Uso tipico | Techos a medida, motores DIY | Techos ya motorizados con un kit |

### 3.2 Asignacion de pines GPIO

Pines a evitar: GPIO6-11 (flash) y los pines de arranque (strapping) 0/2/5/12/15 para cargas. Los GPIO34/35/36/39 son solo entrada y **no tienen pull-up interno** (de ahi las pull-ups externas). Todos los numeros son los valores de fabrica del firmware y se pueden cambiar en la pestana Dome / Hardware.

| GPIO | Variante puente H | Variante kit de puerta |
| ---- | ----------------- | ---------------------- |
| 25 | BTS7960 RPWM (sentido abrir, LEDC 20 kHz) | IN del rele de puerta (ON = abrir, OFF = cerrar); pull-up de 10 kOhm a 3.3 V para que el rele activo-BAJO permanezca OFF durante el reset |
| 26 | BTS7960 LPWM (sentido cerrar) | libre |
| 27 | BTS7960 R_EN + L_EN unidos; pull-down de 10 kOhm a GND (driver desactivado durante el reset) | libre |
| 34 | BTS7960 R_IS, medida de corriente (solo entrada) | libre (solo entrada) |
| 35 | BTS7960 L_IS, medida de corriente (solo entrada) | libre (solo entrada) |
| **Ambas variantes** | | |
| 32 | Final de carrera ABIERTO: microinterruptor NC a GND, pull-up de 10 kOhm a 3.3 V, 1 kOhm serie + 100 nF a GND junto al ESP32 | igual |
| 33 | Final de carrera CERRADO: mismo circuito | igual |
| 39 (VN) | Pulsador ABRIR (NO) a GND, pull-up externa de 10 kOhm + 100 nF | igual |
| 36 (VP) | Pulsador CERRAR (NO) a GND, pull-up externa de 10 kOhm + 100 nF | igual |
| 4 | Pulsador PARO NC a GND, pull-up de 10 kOhm (pulsado o cable roto = PARO) | igual |
| 13 | Baliza/zumbador: 220 Ohm a la puerta del MOSFET, pull-down de 100 kOhm en la puerta | igual |
| 23 | LED de estado WiFi con 330 Ohm a GND | igual |
| 22 / 21 | I2C SDA / SCL, pull-ups de 4.7 kOhm a 3.3 V (omitir si los modulos ya las traen) | igual |
| 0 | Boton BOOT de la placa (pulsacion larga de 3 s = punto de acceso de configuracion) | igual |
| 14, 16, 17, 18, 19 | libres (16/17 = UART2, por ejemplo un futuro sensor de lluvia) | igual |

El firmware solo acepta como salidas los GPIO 4, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32 y 33; como entradas, ademas, 34, 35, 36 y 39; y los pines IS de corriente deben ser de ADC1 (32, 33, 34, 35, 36, 39). Dos funciones no pueden compartir pin: la interfaz rechaza la configuracion con un error que lista los campos en conflicto.

### 3.3 Alimentacion y masas

```
Fuente 12 V DC --> fusible F1 --+--> rama del motor (puente H: F2 -> seta -> B+/B-)
                                +--> baliza / zumbador (+12 V)
                                +--> buck 12 -> 5 V (>= 2 A, LM2596 / MP1584)
                                        +--> ESP32 VIN (5 V)
                                        +--> JD-VCC del modulo rele (kit de puerta)
ESP32 3V3 --> sensores, VCC del lado opto del rele (kit), VCC del IBT-2 (puente H, ver 3.6), todas las pull-ups
Todas las masas se unen en UN solo punto en estrella (menos de la fuente / IN- del buck).
```

- Ajuste el convertidor buck a 5.1 V **antes** de conectar el ESP32.
- Dimensione F1 para la suma de la rama del motor y la electronica; F2 (fusible del motor, 10-15 A lento) protege el cableado del motor y debe ser menor que F1. Use una fuente de 12 V con al menos la corriente de bloqueo del motor mas 2 A de margen.
- El retorno de corriente del motor vuelve al punto en estrella por su propio cable grueso; no lo retorne por masas finas de senal.
- El regulador de 3V3 de una DevKit es limitado (tipicamente unos 500 mA). Los sensores, el lado opto del rele y las pull-ups consumen solo unos mA; no alimente nada mas de ahi.

### 3.4 Sensores I2C (BME280 + MLX90614 + TSL2591 opcional)

Los sensores comparten el bus I2C porque tienen direcciones distintas (BME280 0x76, MLX90614 0x5A, TSL2591 0x29).

```
    ESP32                     BME280                   MLX90614 (GY-906)
    ─────                     ──────                   ─────────────────

    3V3  ───────────┬──────── VCC (3.3V)         ┌─── VCC (3.3V)
                    └────────────────────────────┘

    GND  ───────────┬──────── GND                ┌─── GND
                    └────────────────────────────┘

    GPIO22 (SDA) ───┬──────── SDA                ┌─── SDA
                    └────────────────────────────┘

    GPIO21 (SCL) ───┬──────── SCL                ┌─── SCL
                    └────────────────────────────┘

                              SDO ──── GND
                              (para direccion 0x76)
```

El TSL2591 (opcional) se conecta en paralelo a los mismos cuatro hilos (VCC 3.3 V, GND, SDA, SCL).

> **IMPORTANTE**: El pin SDO del BME280 determina su direccion I2C:
>
> - SDO conectado a **GND** = direccion **0x76** (por defecto en este firmware)
> - SDO conectado a **VCC** = direccion **0x77**
>
> Si su modulo BME280 usa la direccion 0x77, puede cambiarla en la pestana Hardware de la interfaz web.

| Sensor | Direccion I2C | Alimentacion | Notas |
| ------ | ------------- | ------------ | ----- |
| BME280 | 0x76 | 3.3 V | Temperatura/humedad/presion. A la sombra y ventilado (pantalla de radiacion), lejos de fuentes de calor |
| MLX90614 | 0x5A | 3.3 V | Use la version de 3 V (xCx / "3V", por ejemplo MLX90614ESF-BAA...) o un breakout regulado a 3.3 V. Apuntar al cenit con vista despejada, **sin cristal** en el camino (el vidrio normal bloquea el infrarrojo) |
| TSL2591 | 0x29 (fija) | 3.3 V | SQM opcional (activar en la pestana Hardware y reiniciar). Detras de una ventana de vidrio / IR-cut mirando al cenit |

- **Nunca conecte los sensores a 5 V**.
- Mantenga el cable I2C a la cabeza de sensores del cielo corto (< 1-2 m) o use un extensor I2C (por ejemplo P82B715) o par trenzado apantallado (SDA y SCL cada uno trenzado con GND).
- Pull-ups de 4.7 kOhm a 3.3 V en el lado del ESP32; omitirlas si los modulos ya las traen (pull-ups en paralelo bajan demasiado la resistencia).

### 3.5 Cableado - variante puente H (BTS7960 / IBT-2)

![Cableado de la variante puente H (circuito de ejemplo)](docs/hardware/wiring-hbridge.svg)

**Lista de cableado paso a paso:**

| # | Desde | Hasta | Cable |
| - | ----- | ----- | ----- |
| 1 | Fuente + | Fusible principal F1 | rojo, 2.5 mm2 |
| 2 | F1 | Fusible del motor F2 (10-15 A lento) | rojo, 1.5-2.5 mm2 |
| 3 | F2 | Seta de emergencia NC con enclavamiento (corta la alimentacion del motor por hardware) | rojo, 1.5-2.5 mm2 |
| 4 | Seta | IBT-2 B+ | rojo, 1.5-2.5 mm2 |
| 5 | IBT-2 B- | Punto en estrella de GND | negro, 1.5-2.5 mm2 |
| 6 | IBT-2 M+ | Final de sobrerrecorrido LS_OPEN (NC) // diodo D1 | negro, 1.5-2.5 mm2 |
| 7 | LS_OPEN | LS_CLOSE (NC) // diodo D2, y despues terminal 1 del motor | negro, 1.5-2.5 mm2 |
| 8 | Terminal 2 del motor | IBT-2 M- | negro, 1.5-2.5 mm2 |
| 9 | ESP32 GPIO25 | IBT-2 RPWM | azul, 0.25 mm2 |
| 10 | ESP32 GPIO26 | IBT-2 LPWM | azul, 0.25 mm2 |
| 11 | ESP32 GPIO27 | IBT-2 R_EN y L_EN (unidos); 10 kOhm de este nodo a GND | azul, 0.25 mm2 |
| 12 | ESP32 3V3 | IBT-2 VCC (ver 3.6) | magenta, 0.25 mm2 |
| 13 | ESP32 GND (estrella) | IBT-2 GND | negro, 0.25 mm2 |
| 14 | IBT-2 R_IS | nodo A: R_IS de 1 kOhm a GND; despues 1 kOhm serie a GPIO34; en GPIO34: 100 nF a GND y diodo de proteccion (BAT54S o Zener de 3.3 V) a 3V3 | azul, 0.25 mm2 |
| 15 | IBT-2 L_IS | la misma red hacia GPIO35 | azul, 0.25 mm2 |
| 16 | Final de carrera ABIERTO (NC) | un lado a GND, el otro a GPIO32 (10 kOhm a 3V3, 1 kOhm serie, 100 nF a GND junto al ESP) | 0.25 mm2, apantallado si > 5 m |
| 17 | Final de carrera CERRADO (NC) | igual, GPIO33 | 0.25 mm2, apantallado si > 5 m |
| 18 | Pulsadores ABRIR / CERRAR (NO) | GND y GPIO39 / GPIO36 (10 kOhm a 3V3, 100 nF a GND) | 0.25 mm2 |
| 19 | Pulsador PARO (NC) | GND y GPIO4 (10 kOhm a 3V3) | 0.25 mm2 |
| 20 | GPIO13 | 220 Ohm a la puerta del MOSFET; 100 kOhm de la puerta a GND; drenador a baliza -; baliza + a +12 V; 1N4007 en paralelo con la carga (catodo a +12 V) | azul 0.25 mm2 / rojo 0.75 mm2 |
| 21 | GPIO23 | 330 Ohm, anodo del LED; catodo del LED a GND | 0.25 mm2 |
| 22 | GPIO22 / GPIO21 | SDA / SCL de los sensores, 4.7 kOhm a 3V3 cada uno | verde, 0.25 mm2 |
| 23 | Buck OUT+ | ESP32 VIN | naranja, 0.5 mm2 |

### 3.6 Nivel logico del IBT-2

El IBT-2 tiene un buffer de entrada 74HC244. Con VCC = 5 V un 74HC necesita al menos unos 3.5 V para un nivel ALTO valido, lo que las salidas de 3.3 V del ESP32 no garantizan. Por eso alimente la logica del IBT-2 (VCC) desde el rail de **3.3 V**. Alternativa: alimentar VCC con 5 V y poner un adaptador de nivel 74AHCT125 en RPWM, LPWM y EN.

### 3.7 Finales de sobrerrecorrido del motor

Dos finales de carrera NC se cablean en serie con el cable M+ (uno mas alla de cada final de carrera). Cada uno se puentea con un diodo de potencia (por ejemplo 6A10) orientado de forma que, una vez abierto un limite, el motor aun pueda manejarse **hacia atras** para salir de el:

- LS_OPEN corta la corriente de M+ hacia el motor (sentido abrir); D1 conduce en sentido contrario (anodo del lado del motor).
- LS_CLOSE corta la corriente del motor hacia M+ (sentido cerrar); D2 conduce en el sentido opuesto a D1.

Son un respaldo por hardware si un final de carrera o el firmware fallan. Si el motor gira al reves, intercambie M+/M- (o los pines RPWM/LPWM en la configuracion, pero entonces intercambie tambien los papeles de los finales de sobrerrecorrido).

### 3.8 Medida de corriente y `hb_overcurrent_raw`

Cada pin IS entrega una corriente proporcional a la carga: `I_IS = I_carga / k_ILIS`, con k_ILIS de unos 8500 (tipico). Muchas placas IBT-2 no traen resistencia de carga en IS; compruebe la suya y anada R_IS = 1 kOhm a GND. 10 A dan por tanto unos 1.18 mA, es decir unos 1.18 V sobre 1 kOhm.

En una condicion de fallo el pin IS puede entregar hasta unos 4.5 V, de modo que la resistencia serie de 1 kOhm y el diodo de proteccion (BAT54S o Zener de 3.3 V) a 3V3 son **obligatorios** para proteger el pin del ESP32. El condensador de 100 nF filtra el ruido del PWM.

`hb_overcurrent_raw` esta en cuentas del ADC (0-4095, atenuacion de 11 dB, unos 0-3.1 V):

```
cuentas = (I_carga / 8500 * R_IS) / 3.1 * 4095
```

| I_carga | V en R_IS = 1 kOhm | Cuentas (aprox.) |
| ------- | ------------------ | ---------------- |
| 5 A | 0.59 V | 777 |
| 10 A | 1.18 V | 1553 |
| 15 A | 1.76 V | 2331 |

El valor de fabrica es 2500 (unos 16 A con R_IS = 1 kOhm). Con 0 se desactiva. k_ILIS varia entre piezas y el ADC del ESP32 no es lineal cerca de sus limites: trate estos numeros como punto de partida, mida la corriente real de marcha y de bloqueo con una pinza amperimetrica y ajuste. `hb_blanking_ms` (por defecto 300 ms) ignora el pico de arranque del motor.

El firmware lee ambos pines IS cada 10 ms, toma la mediana de 5 muestras y, pasado el tiempo de blanking, declara fallo si la mediana supera `hb_overcurrent_raw`. Ademas, una lectura saturada (>= 4000 cuentas en 3 muestras consecutivas) detiene el motor con el fallo "sense saturated" (cable IS en cortocircuito o mal escalado).

### 3.9 Cableado - variante kit de puerta/garaje

![Cableado de la variante kit de puerta (circuito de ejemplo)](docs/hardware/wiring-gate.svg)

El kit tiene UNA entrada de nivel: contacto cerrado = abrir el techo, contacto abierto = cerrar el techo.

**Lista de cableado paso a paso:**

| # | Desde | Hasta | Cable |
| - | ----- | ----- | ----- |
| 1 | Fuente + | Fusible principal F1 | rojo, 0.75-1.5 mm2 |
| 2 | F1 | buck IN+ y baliza + | rojo, 0.75 mm2 |
| 3 | Buck OUT+ | ESP32 VIN y JD-VCC del rele | naranja, 0.5 mm2 |
| 4 | ESP32 3V3 | VCC del rele (lado opto) | magenta, 0.25 mm2 |
| 5 | ESP32 GPIO25 | IN del rele; 10 kOhm de este nodo a 3V3 | azul, 0.25 mm2 |
| 6 | ESP32 GND / GND del buck | GND del rele | negro, 0.25 mm2 |
| 7 | COM del rele | terminal A de la entrada de nivel "abrir" del kit | 0.5 mm2 |
| 8 | NO del rele | terminal B de la entrada de nivel "abrir" del kit | 0.5 mm2 |
| 9 | Seta de emergencia (NC, enclavada) | terminales STOP / seguridad del kit (en serie) | segun el manual del kit |
| 10 | Finales de carrera, pulsadores, baliza, LED, I2C | identico a los puntos 16-22 de la lista del puente H | ver arriba |

#### 3.9.1 Modulo rele

Use un modulo de 5 V con optoacoplador, **activo en nivel BAJO** (1 canal; 2 canales si prefiere usar el segundo para la baliza):

- **Quite el puente (jumper) JD-VCC.**
- VCC (lado opto) <- **3.3 V**, JD-VCC (bobina del rele) <- 5 V, IN <- GPIO25 con una pull-up de 10 kOhm a 3.3 V.
- Motivo: con VCC a 3.3 V un nivel ALTO del ESP32 (unos 3.3 V) no deja tension en el LED del optoacoplador, y queda totalmente OFF. Con VCC a 5 V un ALTO de 3.3 V dejaria el rele medio activado. La pull-up mantiene la linea en ALTO (rele OFF) mientras el pin del ESP32 esta flotante durante el reset y el arranque.
- ON (BAJO) = contacto cerrado = abrir el techo. En el firmware: `gate_active_low = true` (valor de fabrica).
- Use COM/NO solo como **contacto seco**. Compruebe la tension de la entrada del kit y la capacidad de contacto del rele (solo entradas logicas de baja tension).

#### 3.9.2 Seguridad y comportamiento del kit

- El kit mantiene su propio motor, finales de carrera, deteccion de obstaculos/fuerza y fotocelulas.
- Cablee la seta de emergencia a la **entrada STOP/seguridad del kit**, no solo al ESP32.
- Nuestros finales de carrera NC (GPIO32/33) siguen siendo necesarios: el firmware necesita realimentacion real de posicion.
- El kit **no puede pararse a mitad de recorrido desde el firmware**. Cualquier reinicio o perdida de alimentacion del ESP32 suelta el rele y el kit **cierra el techo**. Es fail-safe por diseno, pero tambien ocurre en una actualizacion OTA o en un reinicio por watchdog. Planifiquelo (no actualice el firmware con el telescopio en una situacion de riesgo). Mas detalles en la seccion 7.10.

### 3.10 Finales de carrera (endstops)

- **Por que NC:** el interruptor esta cerrado (a GND) mientras el techo NO esta en el limite y se abre al llegar al limite. La entrada tiene una pull-up de 10 kOhm, asi que nivel ALTO = limite alcanzado. Un cable roto o un contacto perdido tambien lee ALTO = "alcanzado", lo que detiene el movimiento: el fallo es seguro. El valor de fabrica `endstop_active_low = false` corresponde a este cableado.
- **Antirrebote:** 1 kOhm + 100 nF (constante de tiempo de unos 100 us) junto al ESP32 elimina el ruido de contacto y parte de las interferencias; ademas el firmware filtra con `debounce_ms` (40 ms por defecto).
- **Montaje:** use microinterruptores estancos con palanca de rodillo, montados rigidamente para que el techo empuje la palanca por completo, y ajustelos para que actuen justo antes del tope mecanico. Mantengalos separados de los finales de sobrerrecorrido del motor.
- **Cable:** > 5 m o cerca del motor: par trenzado apantallado (malla a GND solo en el extremo del ESP32), lejos de los cables del motor.
- **Comprobaciones de coherencia en el firmware:**
  - tiempo minimo de recorrido (5000 ms por defecto): un final de carrera alcanzado antes se trata como fallo;
  - el final de carrera del que se parte debe liberarse en `endstop_release_ms` (5000 ms por defecto) desde el inicio;
  - ambos finales activos a la vez = fallo;
  - un final opuesto activo con el techo en reposo = fallo;
  - tiempo maximo de movimiento (60 s por defecto).

### 3.11 Controles locales y baliza

- Los pulsadores ABRIR / CERRAR (NO a GND) inician un movimiento (se comportan igual que una orden remota: ABRIR queda bloqueado si las condiciones son inseguras, salvo anulacion activa); PARO (NC a GND, GPIO4) lo detiene. Un PARO pulsado o un cable de PARO roto leen ambos ALTO = PARO.
- Baliza/zumbador en GPIO13 mediante un MOSFET N (AO3400 o IRLZ44N) con resistencia de puerta de 220 Ohm y pull-down de puerta de 100 kOhm. La carga de 12 V se conmuta en el lado bajo; ponga un diodo 1N4007 en paralelo con cualquier carga inductiva (bobina del zumbador/rele). Valor de fabrica `beacon_active_high = true`.
- La baliza suena/parpadea antes de cada movimiento durante `prewarn_ms` (3000 ms por defecto), permanece encendida durante el movimiento y parpadea a 1 Hz cuando hay una alarma activa.
- El LED WiFi en GPIO23 muestra el estado de la conexion (seccion 3.12); el boton BOOT de la placa (GPIO0), con pulsacion larga de 3 s, arranca el punto de acceso de configuracion.
- Poner un pin de pulsador a `-1` en la pestana Dome desactiva ese pulsador; poner `-1` en el pin de la baliza la desactiva.

### 3.12 LED de estado WiFi (opcional)

```
    ESP32                         LED
    ─────                         ───

    GPIO23 ──── Resistencia 330Ω ──── Anodo (+) LED ──── Catodo (-) ──── GND
                                      (pata larga)       (pata corta)
```

**Patrones del LED:**

| Estado WiFi | Comportamiento del LED |
| ----------- | ---------------------- |
| Conectado a WiFi | Encendido fijo |
| Modo AP (portal cautivo) | Parpadeo rapido (200 ms) |
| Conectando | Parpadeo lento (500 ms) |
| Desconectado | Apagado |

### 3.13 Pinout resumido del ESP32 DevKit V1

Pines usados con los valores de fabrica (el detalle por variante esta en la tabla de la seccion 3.2):

| Pin de la placa | GPIO | Funcion |
| --------------- | ---- | ------- |
| D21 | 21 | I2C SCL (reloj) |
| D22 | 22 | I2C SDA (datos) |
| D23 | 23 | LED WiFi (opcional) |
| D25 / D26 / D27 | 25 / 26 / 27 | Puente H: RPWM / LPWM / EN. Kit de puerta: D25 = IN del rele |
| D34 / D35 | 34 / 35 | Puente H: R_IS / L_IS (medida de corriente, solo entrada) |
| D32 / D33 | 32 / 33 | Final de carrera ABIERTO / CERRADO |
| VN / VP | 39 / 36 | Pulsador ABRIR / CERRAR (solo entrada) |
| D4 | 4 | Pulsador PARO (NC) |
| D13 | 13 | Baliza / zumbador |
| BOOT | 0 | Boton BOOT: 3 s = forzar modo AP |

### 3.14 Checklist de seguridad de la primera puesta en marcha

1. Una **seta de emergencia** por hardware (NC, con enclavamiento) corta la alimentacion del motor (puente H) o la entrada de parada del kit (kit de puerta).
2. Fusibles: F1 en la alimentacion, F2 en la rama del motor, dimensionados para el cableado.
3. Finales de sobrerrecorrido con diodos de bypass en el motor (variante puente H).
4. Primer encendido **con el motor desconectado** (puente H) / con los cables de entrada del kit desconectados (kit de puerta).
5. Con un multimetro, verifique el nivel de reposo **durante el reset** (mantenga EN/RST a nivel bajo): GPIO27/R_EN debe estar en BAJO, IN del rele debe estar en ALTO (rele OFF), nada debe moverse. Verifique tambien durante el arranque.
6. Verifique la lectura de los finales de carrera en la pestana **Dome** de la interfaz web antes de conectar el motor: accione cada final de carrera a mano, confirme el estado correcto (Endstop Open / Endstop Closed) y desenchufe uno para confirmar que un cable roto lee "alcanzado".
7. Verifique el sentido del movimiento con un pulso corto antes de dejar el techo; verifique la seta de emergencia y los pulsadores.
8. Pruebe el limite de corriente (puente H) y el cierre de seguridad automatico en un momento seguro.
9. Variante kit de puerta: recuerde que un reinicio cierra el techo.
10. Cableado de red: no cubierto aqui; use una fuente certificada y una caja adecuada.

---
## 4. Flasheo del Firmware

### 4.1 Archivos necesarios

Para grabar el firmware necesita estos 4 archivos binarios (incluidos en la distribucion):

| Archivo          | Descripcion                                 | Tamano aprox. |
| ---------------- | ------------------------------------------- | ------------- |
| `bootloader.bin` | Cargador de arranque del ESP32              | ~17 KB        |
| `partitions.bin` | Tabla de particiones de la flash            | ~3 KB         |
| `boot_app0.bin`  | Selector de particion OTA                   | ~8 KB         |
| `firmware.bin`   | Firmware principal del monitor de seguridad (incluye la interfaz web) | ~1 MB         |

> **Nota**: la interfaz web (HTML, JavaScript, CSS) va **dentro de `firmware.bin`**. Ya no existe un archivo `spiffs.bin` ni hay que grabar una imagen del sistema de archivos. Si su distribucion todavia incluye un `spiffs.bin` (version antigua), **no lo grabe**.

### 4.2 Instalacion del driver USB

El ESP32 DevKit usa un chip conversor USB-serial. Dependiendo de su placa, sera uno de estos dos:

**Chip CP210x (Silicon Labs)** -- el mas comun en DOIT DevKit V1:

1. Descargar el driver de: https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers
2. Ejecutar el instalador y reiniciar si es necesario

**Chip CH340 (WCH)** -- comun en placas genericas:

1. Descargar el driver de: https://www.wch-ic.com/downloads/CH341SER_EXE.html
2. Ejecutar el instalador

**Verificar la instalacion:**

1. Conectar el ESP32 al PC con el cable USB
2. Abrir el **Administrador de dispositivos** de Windows (clic derecho en Inicio > Administrador de dispositivos)
3. Expandir **Puertos (COM y LPT)**
4. Debe aparecer un puerto como "Silicon Labs CP210x USB to UART Bridge (COM3)" o "USB-SERIAL CH340 (COM6)"
5. **Anotar el numero de puerto COM** (lo necesitara para el flasheo)

> Si no aparece ningun puerto, pruebe con otro cable USB (asegurese de que sea un cable de datos, no solo de carga).

### 4.3 Descarga e instalacion del Flash Download Tool

1. Ir a la pagina oficial de Espressif: https://www.espressif.com/en/support/download/other-tools
2. Descargar **Flash Download Tools (Windows)**
3. Descomprimir el archivo ZIP en cualquier carpeta
4. Ejecutar `flash_download_tool_X.X.X.exe` (no requiere instalacion)

### 4.4 Configuracion del Flash Download Tool

Al abrir la herramienta:

1. **ChipType**: seleccionar **ESP32**
2. **WorkMode**: seleccionar **Develop**
3. Click en **OK**

En la ventana principal, configurar:

| Parametro  | Valor                                         |
| ---------- | --------------------------------------------- |
| SPI SPEED  | 40 MHz                                        |
| SPI MODE   | DIO                                           |
| FLASH SIZE | 32Mbit (4 MB)                                 |
| COM        | El puerto que anoto en el paso 4.2 (ej: COM6) |
| BAUD       | 921600                                        |

### 4.5 Tabla de archivos y direcciones de flasheo

Esta tabla es **critica**. Cada archivo debe grabarse en la direccion exacta indicada. Un error en las direcciones dejara el ESP32 inoperativo.

|     | Archivo          | Direccion (hex) | Notas                 |
| --- | ---------------- | --------------- | --------------------- |
| 1   | `bootloader.bin` | `0x1000`        | Cargador de arranque  |
| 2   | `partitions.bin` | `0x8000`        | Tabla de particiones  |
| 3   | `boot_app0.bin`  | `0xE000`        | Selector OTA          |
| 4   | `firmware.bin`   | `0x10000`       | Firmware principal (incluye la interfaz web) |

### 4.6 Proceso de flasheo paso a paso

1. En la ventana del Flash Download Tool, hay varias filas con casillas de verificacion. Para cada archivo:
   
   - Marcar la **casilla** de la fila
   - Hacer clic en **"..."** para seleccionar el archivo
   - Escribir la **direccion** en el campo de la derecha

2. Configurar las 4 filas segun la tabla de la seccion 4.5

3. Verificar que:
   
   - El **puerto COM** es correcto
   - La **velocidad** es 921600
   - **SPI MODE** es DIO
   - **FLASH SIZE** es 32Mbit

4. Conectar el ESP32 al PC con el cable USB

5. Pulsar el boton **START**

6. **Si el programa no detecta el ESP32**: mantener pulsado el boton **BOOT** del ESP32 mientras pulsa START, y soltar BOOT cuando aparezca "Connecting..." en la consola

7. Esperar a que el proceso termine. Aparecera el mensaje **"FINISH"** con fondo verde

8. El ESP32 se reiniciara automaticamente

> **Tiempo estimado**: el flasheo completo tarda entre 30 y 60 segundos a 921600 baudios.

### 4.7 Verificacion del flasheo exitoso

Para verificar que el firmware se grabo correctamente:

1. Abrir un programa de terminal serial:
   
   - **PuTTY** (gratuito): https://www.putty.org/
   - **Tera Term** (gratuito): https://teratermproject.github.io/
   - O cualquier otro terminal serial

2. Configurar:
   
   - Puerto: el COM del ESP32
   - Velocidad: **115200** baudios
   - Datos: 8 bits, sin paridad, 1 bit de parada (8-N-1)

3. Pulsar el boton **EN** (reset) del ESP32

4. Debe aparecer en la consola:

```
# AlpacaESP32 Safety Monitor v2.1.2
# SettingsManager: No config file, using defaults
# WiFiManager: No stored credentials, starting AP mode
# WiFiManager: AP started, SSID: 'alpaca_esp32' (WPA2), IP: 192.168.4.1
```

Si ve este mensaje, el firmware esta correctamente instalado. Proceda a la seccion 5 para la configuracion inicial.

### 4.8 Solucion de problemas de flasheo

| Problema                         | Causa probable                         | Solucion                                                                         |
| -------------------------------- | -------------------------------------- | -------------------------------------------------------------------------------- |
| "Failed to connect to ESP32"     | El ESP32 no entra en modo bootloader   | Mantener pulsado BOOT al iniciar el flasheo                                      |
| No aparece puerto COM            | Driver no instalado o cable incorrecto | Instalar driver (seccion 4.2), probar otro cable USB                             |
| Flasheo muy lento                | Velocidad baja configurada             | Subir a 921600 baudios                                                           |
| "Invalid head of packet"         | Cable USB defectuoso                   | Probar con otro cable                                                            |
| El ESP32 no arranca tras flasheo | Direcciones incorrectas                | Verificar las 4 direcciones de la tabla 4.5                                      |
| "A fatal error occurred"         | Flash protegida o danada               | Probar: `Erase` primero (boton ERASE en la herramienta), luego flashear de nuevo |


### 4.9 Que se conserva al reflashear

| Dato | Flasheo por cable de los 4 archivos (sin borrar la flash) | Actualizacion OTA (seccion 10) |
| ---- | ------------------------------------------------ | ------------------------------ |
| Redes WiFi, clave de API (digest), contrasena MQTT, contrasena del AP, identidad del Dome (NVS) | Se conservan (la particion NVS no se escribe; solo la borra la opcion ERASE / `erase_flash`) | Se conservan |
| Configuracion `/config.json` y nombres Alpaca `/settings.json` (SPIFFS) | Se conservan: grabar los 4 archivos en sus direcciones no escribe la particion SPIFFS. **Solo se pierden con un borrado completo de la flash** (boton ERASE / `erase_flash`); entonces vuelven los valores de fabrica. Exporte un respaldo antes (seccion 11) | Se conservan |

> **Importante**: si borra la flash por completo (ERASE / `erase_flash`) la configuracion del techo vuelve a `driver_type = 0` (sin configurar), ademas de perderse las redes WiFi y la clave de API (NVS). Reconfigure el driver en la pestana Dome o importe su respaldo. Con un flasheo normal de los 4 archivos esto no ocurre. Si la particion SPIFFS esta vacia o sin formatear, el firmware la formatea automaticamente en el primer arranque.

---

## 5. Primer Arranque y Portal Cautivo

### 5.1 Que sucede en el primer arranque

Cuando el ESP32 arranca por primera vez con el firmware nuevo (dispositivo de fabrica):

1. El sistema detecta que **no hay credenciales WiFi almacenadas**
2. Automaticamente inicia en **modo AP (Access Point)**, creando una red WiFi propia
3. El nombre de la red (SSID) es el **hostname** del dispositivo, por defecto **`alpaca_esp32`** (se puede cambiar en la pestana Hardware)
4. La red esta protegida con WPA2 y la contrasena de fabrica es **`alpaca-setup`**. *(Excepcion: un dispositivo migrado desde la v2.0 conserva un AP **abierto**, sin contrasena, para que nadie quede fuera tras la actualizacion; ver seccion 16.)*
5. La IP del ESP32 en esta red es **192.168.4.1**
6. Se activa un **portal cautivo** con un servidor DNS que resuelve cualquier nombre a 192.168.4.1
7. El techo arranca **sin configurar** (`driver_type = 0`) y no se mueve hasta que usted elija el tipo de motor (seccion 6.7)

> **Recomendacion**: cambie la contrasena del AP (pestana Hardware) y configure una **clave de API** (seccion 7.12) en cuanto termine la configuracion inicial. La interfaz web muestra un aviso amarillo mientras no haya clave de API.

### 5.2 Conexion al punto de acceso (AP)

1. En su telefono movil, tablet o portatil, abra la **lista de redes WiFi disponibles**
2. Busque la red **`alpaca_esp32`** (o el hostname que haya configurado)
3. Conectese a ella e introduzca la contrasena **`alpaca-setup`** (si el AP es abierto no se pide contrasena)
4. Es posible que su dispositivo muestre un aviso de "Red sin Internet" -- esto es normal
5. El **portal cautivo** funciona: las comprobaciones de conectividad que hacen Android, iOS y Windows (`/generate_204`, `/hotspot-detect.html`, `/connecttest.txt`, `/ncsi.txt`) se redirigen a la pagina de configuracion, de modo que en muchos dispositivos se abre automaticamente la hoja del portal cautivo. Ademas, cualquier peticion a `http://192.168.4.1/` se redirige a `/setup`
6. Si no se abre automaticamente, abra manualmente el navegador y vaya a: **http://192.168.4.1/setup**

### 5.3 Configuracion WiFi inicial

Una vez en la interfaz web:

1. Haga clic en la pestana **WiFi**
2. Pulse el boton **Scan** para buscar redes WiFi cercanas
3. Espere unos segundos mientras el ESP32 escanea (la tabla se llenara con las redes encontradas)
4. Haga clic en **Select** junto a su red WiFi domestica
5. El nombre de la red (SSID) se rellenara automaticamente en el campo
6. Escriba la **contrasena** de su red WiFi (8 a 63 caracteres, o vacia para una red abierta)
7. Pulse **Connect & Save**
8. El sistema guardara las credenciales y se conectara a su red (tarda unos segundos)

**WiFi multi-red y reconexion:**

- Se almacenan hasta **3 redes**. Al arrancar, el ESP32 las prueba por orden de prioridad (15 s como maximo por red). Si todas fallan, abre el AP de configuracion.
- La **reconexion no bloquea**: si la red WiFi se cae durante el funcionamiento, el ESP32 la reintenta solo, con una espera creciente de 5 s hasta 60 s. El monitor de seguridad, los sensores y el control del techo siguen funcionando mientras no hay WiFi (el cierre automatico no depende de la red).
- Si esta en modo AP por haber fallado el arranque, reintenta las redes almacenadas cada 5 minutos (no lo hace mientras haya un cliente conectado al AP, para no molestarle mientras configura).
- Tras conectar desde el AP, este se apaga por si solo al cabo de 60 s si ya no queda ningun cliente conectado.

> **Nota**: Las credenciales WiFi se guardan en memoria no volatil (NVS) del ESP32. Sobreviven a reinicios, a actualizaciones OTA y a reflashear el firmware.

### 5.4 Verificacion de la conexion

Una vez conectado a su red WiFi domestica, el ESP32 obtendra una IP de su router. Para conocer la IP:

**Opcion A - Monitor serial:**
Si tiene un terminal serial conectado (seccion 4.7), vera:

```
# WiFiManager: Connected to 'SuRedWiFi', IP: 192.168.1.xxx
# WiFiManager: mDNS started as 'alpaca-esp32.local'
```

**Opcion B - Tabla DHCP del router:**
Acceda a la configuracion de su router y busque el dispositivo "alpaca-esp32" (o su hostname) en la lista de clientes DHCP. Se recomienda una **reserva DHCP** para que la IP no cambie.

**Opcion C - mDNS:**
Si su PC soporta mDNS (Windows 10/11 lo soportan), puede acceder directamente a:

```
http://alpaca-esp32.local/setup
```

> **Nota**: los nombres DNS no admiten el caracter `_`; el firmware lo sustituye por `-` en el nombre mDNS. El hostname `alpaca_esp32` se anuncia por tanto como `alpaca-esp32.local`. El SSID del AP, en cambio, usa el hostname tal cual.

### 5.5 Acceso a la interfaz web

Abra su navegador y vaya a:

```
http://<IP_del_ESP32>/setup
```

Por ejemplo: `http://192.168.1.167/setup`. Tambien funciona `http://<IP>/` (redirige a `/setup`).

Vera la interfaz de configuracion con 9 pestanas. La seccion 6 describe cada pestana en detalle.

**Idioma**: los botones **EN / ES** de la cabecera cambian el idioma de la interfaz (ingles / espanol). La eleccion se recuerda en ese navegador; la primera vez se usa el idioma del navegador. Los nombres de las pestanas y campos de este manual siguen la interfaz en ingles.

### 5.6 Uso del boton BOOT para forzar modo AP

Si necesita reconfigurar el WiFi en el futuro (por ejemplo, si cambio la contrasena de su router o mudo el equipo a otra red):

1. **Mantenga pulsado el boton BOOT** del ESP32 (marcado como "BOOT" en la placa, es el boton GPIO 0)
2. Mantengalo pulsado durante **3 segundos**
3. El ESP32 entrara en modo AP independientemente de su estado actual (y se queda en AP hasta que se reinicie o conecte a una red desde la interfaz)
4. En el monitor serial vera: `# WiFiManager: Boot button long press - starting AP mode`
5. Conectese a la red `alpaca_esp32` y reconfigure el WiFi

Tambien puede arrancar el AP desde la pestana WiFi con el boton **Start AP Mode** (requiere la clave de API si hay una configurada).

> **Nota**: Esta accion no borra las credenciales almacenadas. Simplemente fuerza el modo AP para poder acceder a la configuracion.

### 5.7 Primeros pasos recomendados

1. Configure la red WiFi (seccion 5.3) y reconecte el PC a su red habitual.
2. En la pestana **Hardware**, fije una **clave de API** y cambie la contrasena del AP (seccion 6.5).
3. Revise la pestana **Status**: los sensores deben aparecer en OK.
4. Siga el **checklist de la seccion 3.14** con el motor desconectado.
5. Solo entonces elija el **tipo de driver** en la pestana **Dome** (seccion 6.7), configure los pines si no usa los de fabrica y pruebe los finales de carrera a mano.

---

## 6. Interfaz Web de Configuracion

### 6.1 Vista general de la interfaz

La interfaz web tiene un diseno moderno con fondo azul-gris oscuro y un contenedor central. Utiliza Bootstrap para la maquetacion y es accesible desde cualquier navegador moderno, incluyendo dispositivos moviles.

La interfaz consta de **9 pestanas** en la parte superior:

```
[ Status | WiFi | Devices | Hardware | Safety | Dome | MQTT | OTA | Backup ]
```

**Caracteristicas:**

- Sobre las pestanas hay un campo **API key (this browser)** y un boton **Use**: si ha configurado una clave de API en el dispositivo, escribala ahi para que el navegador la envie en cada operacion que la requiere (se guarda en este navegador)
- Los datos se cargan de forma **diferida** al hacer clic en cada pestana (no todo a la vez)
- Cada pestana tiene un boton **Refresh** para recargar los datos y un boton **Save** para guardar cambios
- Los mensajes de exito o error aparecen en alertas coloreadas debajo de los formularios. Si el dispositivo rechaza una configuracion (HTTP 400) la alerta lista los **campos que fallan y el motivo**; no se aplica nada en ese caso
- Los cambios que requieren reinicio (pines, tipo de driver, hostname, TSL2591) se anuncian en la alerta tras guardar

**Avisos (banners) bajo las pestanas:**

| Aviso | Significado |
| ----- | ----------- |
| Amarillo: "No API key is configured..." | Cualquiera en la red puede cambiar la configuracion, flashear firmware y operar el techo. Configure una clave en la pestana Hardware |
| Amarillo: "Invalid stored values were replaced by defaults at boot: ..." (`config_sanitized`) | Al arrancar se encontraron valores guardados invalidos y se sustituyeron por los de fabrica. Revise esos campos |
| Rojo: "The stored configuration could not be read..." (`config_recovered`) | `/config.json` estaba danado: se arranca con los valores de fabrica y el archivo danado se conserva como `/config.bad.json`. Revise toda la configuracion o importe un respaldo |

### 6.2 Pestana Status (Estado)

La pestana Status muestra el estado actual del sistema.

#### Tabla de Estado de Sensores

Una fila por cada sensor registrado (BME280, MLX90614 y, si esta activado, TSL2591):

| Columna | Descripcion |
| ------- | ----------- |
| Sensor | Nombre del sensor |
| Health | Indicador de salud con codigo de color |
| Age | Segundos desde la ultima lectura correcta (N/A si nunca hubo) |
| Values | Valores actuales: temperature, humidity, pressure, dewpoint, sky_temp, cloud_cover, sky_brightness, sky_quality, segun el sensor |

**Codigos de color del estado:**

| Badge | Significado | Descripcion |
| ----- | ----------- | ----------- |
| OK (verde) | Funcionando | El sensor responde correctamente |
| DEGRADED (amarillo) | Degradado | 1-4 fallos consecutivos de lectura |
| FAILED (rojo) | Fallido | 5 o mas fallos consecutivos |

Cuando un sensor esta en estado FAILED, el sistema intenta reconectarlo automaticamente cada 10 segundos. Las lecturas fuera de rango fisico se tratan como fallos.

#### Tabla de Estado de Seguridad

Muestra el resultado de la evaluacion de seguridad:

| Campo | Descripcion |
| ----- | ----------- |
| Effective safety | Badge SAFE / UNSAFE / UNKNOWN: la **seguridad efectiva**, el mismo valor que devuelve `IsSafe` de Alpaca y que publica MQTT (seccion 7.9) |
| Verdict | Veredicto del motor de seguridad (SAFE o UNSAFE, durante el periodo de gracia de *Delay to Close* sigue siendo SAFE) |
| State | Estado actual de la maquina: SAFE, UNSAFE, TRANSITIONING_TO_SAFE, TRANSITIONING_TO_UNSAFE |
| Metricas individuales | Estado seguro/inseguro y valor de cada metrica (temperature, sky_temp, humidity, dew_margin) |

**Boton Refresh**: recarga todos los valores del servidor.

### 6.3 Pestana WiFi

Gestiona la conexion WiFi del dispositivo.

#### Seccion Estado WiFi

| Campo | Descripcion |
| ----- | ----------- |
| Mode | connected, ap_mode, disconnected, connecting |
| SSID | Nombre de la red conectada actualmente |
| IP | Direccion IP actual (de la red o 192.168.4.1 en modo AP) |
| RSSI | Intensidad de senal en dBm (mas cercano a 0 = mejor) |

#### Seccion Redes Almacenadas

Muestra hasta **3 redes WiFi** guardadas. Para cada red: SSID, prioridad (0 = maxima) y un boton **Del** para eliminarla. Las contrasenas nunca se muestran.

En cada arranque, el ESP32 intenta conectarse a las redes almacenadas en orden de prioridad. Si la primera falla, prueba la siguiente, y asi sucesivamente (ver 5.3).

#### Seccion Redes Disponibles

- Pulse **Scan** para buscar redes WiFi cercanas
- El escaneo es asincrono y tarda unos 3-5 segundos
- Para cada red encontrada se muestra SSID, RSSI, si es abierta o cifrada y un boton **Select** que rellena el campo SSID

#### Formulario Add Network

| Campo | Tipo | Descripcion |
| ----- | ---- | ----------- |
| SSID | Texto | Nombre de la red (1-32 caracteres; se rellena al pulsar Select) |
| Password | Contrasena | Contrasena de la red WiFi (vacia o 8-63 caracteres) |

**Botones:**

- **Connect & Save**: guarda la red y se conecta (la conexion se inicia 1.5 s despues de pulsar)
- **Start AP Mode**: fuerza el modo portal cautivo

Estas acciones (y borrar una red) requieren la clave de API si esta configurada.

> **Nota**: La conexion es diferida: el boton responde inmediatamente y la conexion real se ejecuta 1.5 segundos despues. Esto permite que la respuesta HTTP llegue al navegador antes de que cambie la red. Si la conexion falla, el ESP32 vuelve al modo AP.

### 6.4 Pestana Devices (Dispositivos ASCOM)

Esta pestana muestra la configuracion de los dispositivos ASCOM Alpaca. Aparecen sub-pestanas para cada dispositivo registrado:

- **SafetyMonitor** (dispositivo 0)
- **ObservingConditions** (dispositivo 0)
- **Dome** (dispositivo 0)

Cada dispositivo muestra un formulario generado dinamicamente por la libreria jsonFormer, con:

- **General**: nombre y descripcion editables (el UID es de solo lectura y no se puede cambiar ni importar)
- **State**: valores en vivo de solo lectura (temperaturas, humedad, estado de seguridad, tiempos de espera, estado de los sensores...)
- Solo en el **Dome**: **Configuration > Safety_Override** (anulacion de seguridad, ver 7.9) y estado en vivo del techo, finales de carrera y alarma

**Botones:**

- **Refresh**: recarga la configuracion desde el ESP32
- **Update**: aplica los cambios **solo en RAM** (se pierden al reiniciar)
- **Save**: guarda los cambios en la **memoria flash** (persisten tras reinicio)

> **Nota**: Normalmente no necesita cambiar nada en esta pestana salvo que quiera ajustar los nombres o la descripcion de los dispositivos ASCOM. Los umbrales de seguridad y los pines **no** se configuran aqui sino en las pestanas Safety y Dome. Guardar y aplicar cambios de este formulario requiere la clave de API si esta configurada.

### 6.5 Pestana Hardware

Configura el hostname, el bus I2C, los sensores opcionales y los secretos de acceso.

| Campo | ID | Valor por defecto | Descripcion |
| ----- | -- | ----------------- | ----------- |
| Hostname | hw-hostname | `alpaca_esp32` | Nombre del dispositivo: SSID del modo AP y nombre mDNS. 1-32 caracteres: letras, cifras, `-` y `_`. **Requiere reinicio** |
| I2C SDA Pin | hw-sda | 22 | GPIO de datos I2C (0-33, no 6-11) |
| I2C SCL Pin | hw-scl | 21 | GPIO de reloj I2C (0-33, no 6-11) |
| BME280 Address (hex) | hw-bme-addr | 0x76 | Direccion I2C del BME280 (0x08-0x77) |
| MLX90614 Address (hex) | hw-mlx-addr | 0x5A | Direccion I2C del MLX90614 (0x08-0x77, distinta de la del BME280) |
| NTP server | hw-ntp | `pool.ntp.org` | Servidor de hora (nombre de host o IP, letras, cifras, `-` y `.`, maximo 63; **vacio = NTP desactivado**). Se aplica sin reiniciar y se configura una vez en cada conexion WiFi. Con la hora puesta, `devicestate` de Alpaca incluye `TimeStamp` y `GET /api/hardware` devuelve `time_synced: true`. Hace falta salida a Internet (si el observatorio no la tiene, indique un servidor local o deje el campo vacio) |
| TSL2591 SQM sensor (0x29) | hw-tsl-enabled | Desmarcada | Activa el sensor opcional de brillo/calidad del cielo. **Requiere reinicio** |
| WiFi LED Pin | hw-led | 23 | GPIO del LED indicador WiFi. Use -1 para desactivar |
| Measure Interval (ms) | hw-interval | 5000 | Intervalo de lectura de sensores. Rango 3000-3600000 ms. Debe cumplirse ademas que "Safety verdict stale after" (pestana Dome) sea al menos el doble |
| SQM calibration offset | hw-sqm-offset | 0.0 | Desplazamiento de calibracion del SQM, en mag/arcsec2 (-20 a 20) |
| Setup AP password | hw-appw | `alpaca-setup` en dispositivos de fabrica, vacia (abierto) en dispositivos migrados | Contrasena WPA2 del AP de configuracion: 8-63 caracteres. Se aplica la proxima vez que arranque el AP. Dejar vacio = mantener la actual; la casilla **Open setup AP** la elimina (AP abierto). **Se almacena solo en NVS y nunca se muestra** |
| API key | hw-apikey | (sin clave) | Clave de API, maximo 32 caracteres. Dejar vacio = mantener la actual; la casilla **Clear API key** desactiva la proteccion. **Se almacena solo como hash SHA-256 en NVS y nunca se devuelve** |

Junto a los campos de contrasena de AP y clave de API se indica entre parentesis si ya hay un valor configurado (`set` / `not set`).

> **ATENCION**: Los cambios en los pines I2C o en las direcciones reconfiguran el bus de sensores sin necesidad de reiniciar; si tras el cambio algun sensor queda en FAILED, compruebe el cableado y reinicie. El cambio de hostname y la activacion del TSL2591 **si requieren reinicio** (la respuesta de guardado lo indica). Los pines de I2C y del LED se validan contra los pines del techo: dos funciones no pueden compartir pin.

**Botones:**

- **Refresh**: recarga la configuracion actual
- **Save**: valida, guarda en flash y aplica (requiere la clave de API si esta configurada)

### 6.6 Pestana Safety (Seguridad)

Esta es una de las pestanas mas importantes. Configura los umbrales que determinan si las condiciones son seguras para observar. (La logica completa esta en la seccion 7.)

#### Metricas de seguridad

Cada metrica tiene 5 parametros configurables:

| Parametro | Descripcion |
| --------- | ----------- |
| Enabled | Casilla para activar/desactivar esta metrica |
| **Veto** | Si esta marcada, que esta metrica este **insegura o no tenga dato valido** fuerza UNSAFE por si sola, sin importar el peso ni las demas metricas |
| Arm (seguro) | Umbral para pasar a estado seguro |
| Disarm (inseguro) | Umbral para pasar a estado inseguro |
| Weight (peso) | Peso relativo en el calculo ponderado de las metricas que no son veto (0.0 a 1.0) |

La diferencia entre Arm y Disarm es la **histeresis**: evita que el sistema oscile rapidamente entre seguro e inseguro cuando los valores estan cerca del limite. Si por error se introducen invertidos, el firmware los intercambia automaticamente (y lo anota en el monitor serial).

#### Metrica: Temperatura ambiente (Ambient Temp)

| Parametro | Valor por defecto | Logica |
| --------- | ----------------- | ------ |
| Arm | 1.0 C | Seguro cuando la temperatura ambiente es **mayor** que este valor |
| Disarm | 0.0 C | Inseguro cuando la temperatura ambiente es **menor** que este valor |
| Weight | 1.0 | Peso completo en el calculo |
| Veto | No | |

*Ejemplo: Con los valores por defecto, si la temperatura baja de 0 C la metrica pasa a insegura. No vuelve a seguro hasta que supere 1 C.*

#### Metrica: Temperatura del cielo (Sky Temp)

| Parametro | Valor por defecto | Logica |
| --------- | ----------------- | ------ |
| Arm | -16.0 C | Seguro cuando la temperatura del cielo es **menor** que este valor (cielo despejado) |
| Disarm | -15.0 C | Inseguro cuando la temperatura del cielo es **mayor** que este valor (nubes) |
| Weight | 1.0 | Peso completo en el calculo |
| **Veto** | **Si** | Es la unica metrica con veto por defecto: nubes o falta de dato del sensor de cielo = UNSAFE |

*Un cielo despejado tiene una temperatura infrarroja muy baja (< -20 C). Las nubes irradian calor y la temperatura sube.*

#### Metrica: Humedad relativa (Humidity)

| Parametro | Valor por defecto | Logica |
| --------- | ----------------- | ------ |
| Arm | 85.0 % | Seguro cuando la humedad es **menor** que este valor |
| Disarm | 90.0 % | Inseguro cuando la humedad es **mayor** que este valor |
| Weight | 1.0 | Peso completo en el calculo |
| Veto | No | |

*Humedad alta puede causar condensacion en la optica.*

#### Metrica: Margen de punto de rocio (Dew Margin)

| Parametro | Valor por defecto | Logica |
| --------- | ----------------- | ------ |
| Arm | 6.0 C | Seguro cuando (temperatura - punto de rocio) es **mayor** que este valor |
| Disarm | 5.0 C | Inseguro cuando (temperatura - punto de rocio) es **menor** que este valor |
| Weight | 1.0 | Peso completo en el calculo |
| Veto | No | |

*El punto de rocio (calculado con la formula de Magnus) es la temperatura a la que el aire se satura de humedad. Si la temperatura ambiente se acerca al punto de rocio (margen pequeno), hay riesgo de condensacion.*

#### Parametros globales de seguridad

| Campo | ID | Valor por defecto | Rango | Descripcion |
| ----- | -- | ----------------- | ----- | ----------- |
| Delay to Open (s) | sf-delay-open | 1200 (20 min) | 0-86400 | Tiempo que las condiciones deben permanecer seguras antes de declarar SAFE (apertura permitida). No se aplica a la primera evaluacion tras un arranque (ver 7.1) |
| Delay to Close (s) | sf-delay-close | 120 (2 min) | 0-86400 | **Periodo de gracia**: tras detectar condiciones inseguras (con datos validos) `IsSafe` sigue siendo true durante este tiempo; si las condiciones se recuperan antes no pasa nada, y si persisten se declara UNSAFE y se cierra. **0 = inmediato**. Si la causa es la **falta de datos** (una metrica con veto sin dato valido: sensor fallido, caducado o ausente, o todos los sensores fallidos) no hay gracia: UNSAFE de inmediato |
| Trend Window (s) | sf-trend-window | 300 (5 min) | 60-3600 | Ventana de tiempo para el analisis de tendencias (12 muestras) |
| Humidity trend threshold (%RH/min) | sf-trend-thresh | 5.0 | > 0 | Subida de humedad por minuto que fuerza estado inseguro |
| Sky temperature trend threshold (C/min) | sf-sky-trend | 1.0 | > 0 | Subida de la temperatura del cielo por minuto que fuerza estado inseguro |
| Sensor stale limit, minimum (ms) | sf-stale-min | 60000 | 5000-3600000 | Minimo del limite de antiguedad de una lectura |
| Sensor stale limit, x measure interval | sf-stale-factor | 3 | 1-20 | Factor sobre el intervalo de medida. Una lectura es **obsoleta** si su antiguedad supera `max(minimo, factor x intervalo)` |

> **Consejo**: El delay_to_open largo (20 minutos) es conservador a proposito. Garantiza que las condiciones son realmente estables antes de abrir. Puede reducirlo si su zona tiene clima estable, pero no se recomienda bajarlo de 300 segundos (5 minutos).

**Botones:**

- **Refresh**: recarga los umbrales actuales
- **Save**: valida, guarda en flash y aplica inmediatamente (requiere la clave de API si esta configurada)

### 6.7 Pestana Dome (Techo)

Configura y controla el techo corredizo. Los cambios de **tipo de driver y de pines requieren reiniciar**; los **tiempos se aplican en caliente** (con el techo en reposo).

#### Estado en vivo y botones de mando

Un recuadro (se actualiza cada 5 s mientras la pestana esta abierta) muestra:

| Campo | Descripcion |
| ----- | ----------- |
| Shutter | Estado del techo: Open, Closed, Opening, Closing, Error |
| Endstop Open / Endstop Closed | Estado de los finales de carrera (utiles para el paso 6 del checklist 3.14) |
| Reason | Motivo del ultimo cambio de estado (por ejemplo "endstop", "command", "STOP pressed") |
| Driver / Fault | Driver en funcionamiento (`hbridge`, `gate`, `none`) y fallo del driver (none, overcurrent, sense saturated, unconfigured) |
| Error cause | Causa del estado Error (`timeout`, `driver_fault`, `both_endstops`, `plausibility`, `stop_pressed`, `position_unknown`, `aborted`, `unconfigured`) |
| Effective safety (age) | Seguridad efectiva usada por el techo (safe / unsafe / unknown) y la antiguedad del veredicto en ms |
| ALARM | Aparece en rojo si el supervisor ha levantado una alarma (ver 7.9) |

Botones **Open**, **Close** y **Abort**: usan las rutas REST `POST /api/dome/open`, `/close` y `/abort` (requieren la clave de API si esta configurada; no dependen de que un cliente Alpaca haya "conectado" el Dome). Pasan por la misma comprobacion previa y la misma cola de ordenes que las ordenes Alpaca, y la alerta muestra el resultado (`accepted`, `noop`, `blocked_by_safety`, `busy`, `faulted`, ...). **Open** respeta la seguridad: se rechaza si las condiciones no son seguras salvo anulacion activa. **Abort** no es posible con el kit de puerta (ver 7.10).

El boton **Clear error** aparece solo con el techo en estado **Error** (`POST /api/dome/clear_error`): vuelve a deducir la posicion de los finales de carrera (Open / Closed) y borra el fallo del driver y la alarma. **Nunca mueve el techo**. Si las condiciones son inseguras, el supervisor puede cerrar despues un techo que quede Open. Antes solo una orden Close aceptada salia del estado Error.

#### Driver

| Campo | Valor de fabrica | Descripcion |
| ----- | ---------------- | ----------- |
| Driver type | 0 | **0** None (sin configurar), **1** H-bridge (BTS7960 / IBT-2, motor DC), **2** Gate kit (una entrada de nivel). Para cambiarlo hay que marcar la casilla **I confirm changing the driver type** (el techo debe estar en reposo); se aplica tras reiniciar. Sin la confirmacion el dispositivo contesta 400 |

Segun el driver elegido, el formulario muestra solo la seccion que corresponde.

#### H-bridge (BTS7960)

| Campo | Defecto | Rango | Descripcion |
| ----- | ------- | ----- | ----------- |
| RPWM pin (open) | 25 | salida | PWM del sentido abrir |
| LPWM pin (close) | 26 | salida | PWM del sentido cerrar |
| EN pin (R_EN + L_EN) | 27 | salida | Habilitacion del puente (bajo = motor libre) |
| R_IS pin / L_IS pin | 34 / 35 | pines ADC1; -1 = apagado | Medida de corriente de cada sentido |
| PWM frequency (Hz) | 20000 | 1000-40000 | Frecuencia del PWM |
| Ramp time (ms) | 1500 | 0-10000 | Rampa lineal de aceleracion al arrancar |
| Max duty (%) | 100 | 10-100 | Ciclo de trabajo maximo del PWM |
| Overcurrent (ADC raw, 0 = off) | 2500 | 0 o 100-4095 | Umbral de sobrecorriente en cuentas del ADC. **Formula y tabla en la seccion 3.8**: `cuentas = (I / 8500 * R_IS) / 3.1 * 4095` (5 A = 777, 10 A = 1553, 15 A = 2331 con R_IS = 1 kOhm). Mida la corriente real y ajuste |
| Current blanking (ms) | 300 | 0-5000 | Tiempo tras el arranque durante el que se ignora la corriente (pico de arranque) |

Al superar el umbral el motor se detiene y el techo pasa a Error con fallo "overcurrent"; el supervisor reintenta **una vez** el cierre si las condiciones son inseguras y, si vuelve a fallar, levanta una alarma.

#### Gate kit

| Campo | Defecto | Descripcion |
| ----- | ------- | ----------- |
| Gate output pin | 25 | Salida de nivel hacia el rele / kit |
| Output polarity | Active LOW (marcada) | Marcada: ON = pin en BAJO (modulo rele activo en bajo, el recomendado en 3.9.1). Desmarcada: ON = pin en ALTO. ON = abrir, OFF = cerrar |

#### Endstops

| Campo | Defecto | Descripcion |
| ----- | ------- | ----------- |
| Endstop Open Pin / Endstop Close Pin | 32 / 33 | Entradas de los finales de carrera |
| Endstop Active Low | Desmarcada (false) | **Desmarcada (valor de fabrica): nivel ALTO = limite alcanzado**, que es el comportamiento del montaje NC con pull-up de 3.10 (microinterruptor NC a GND: se abre en el limite; cable roto = "alcanzado" = seguro). **Marcada: nivel BAJO = limite alcanzado**, solo para microinterruptores NO a GND. *(La etiqueta de la interfaz es "Endstop input active LOW (tick only for NO switches to GND; leave unticked for the recommended NC wiring: HIGH = limit reached)". Verifique el resultado en el recuadro de estado.)* |

#### Local buttons (-1 = disabled)

| Campo | Defecto | Descripcion |
| ----- | ------- | ----------- |
| Open button pin | 39 | Pulsador ABRIR (NO a GND) |
| Close button pin | 36 | Pulsador CERRAR (NO a GND) |
| STOP button pin (wired NC) | 4 | Pulsador PARO cableado NC: ALTO = pulsado o cable roto |

#### Beacon / buzzer (-1 = disabled)

| Campo | Defecto | Descripcion |
| ----- | ------- | ----------- |
| Beacon pin | 13 | Salida de la baliza |
| Beacon polarity | Active HIGH (marcada) | Nivel que enciende la baliza |

#### Timing (ms)

| Campo | Defecto | Rango | Descripcion |
| ----- | ------- | ----- | ----------- |
| Move Timeout | 60000 | 5000-600000 | Tiempo maximo de un movimiento. Con puente H, se reintenta una vez antes de dar error "Timeout" |
| Reversal Dead-time | 1500 | 100-30000 | Pausa obligatoria antes de invertir el sentido del motor |
| Input Debounce | 40 | 5-500 | Antirrebote de finales de carrera y pulsadores |
| Retry Pause | 1500 | 100-30000 | Pausa antes del reintento tras un timeout |
| Pre-move warning | 3000 | 0-30000 | Aviso con la baliza antes de cada movimiento |
| Min travel time (plausibility) | 5000 | 0-300000 (< Move Timeout) | Si se alcanza el final de carrera de destino antes de este tiempo, se considera fallo de coherencia ("endstop reached too fast") |
| Start endstop release time (plausibility) | 5000 | 500-300000 | El final de carrera de partida debe liberarse en este tiempo o es fallo ("start endstop not released") |
| Safety override expiry (s) | 1800 | 60-86400 | Caducidad de la anulacion de seguridad |
| Safety verdict stale after (ms) | 30000 | 5000-600000 (>= 2 x Measure Interval) | Un veredicto de seguridad mas antiguo que esto cuenta como INSEGURO (ver 7.9) |
| Boot grace, no auto action (ms) | 90000 | 0-600000 | Gracia de arranque: mientras no hay veredicto, no se actua automaticamente |
| Supervisor retry backoff (ms) | 60000 | 1000-3600000 | Espera entre reintentos automaticos de cierre |
| Supervisor max close attempts | 3 | 1-10 | Numero de reintentos automaticos antes de alarma |

#### Safety

| Campo | Descripcion |
| ----- | ----------- |
| Safety Override | **Allow open while UNSAFE (RAM only, expires automatically)**: permite abrir con condiciones inseguras. Solo vive en RAM (se pierde al reiniciar) y caduca tras *Safety override expiry*. Mientras esta activa, el supervisor **no** cierra automaticamente. Ver 7.9 |

**Botones:**

- **Refresh**: recarga la configuracion y el estado actual
- **Save**: valida (rangos, pines permitidos, conflictos de pin entre funciones), guarda y aplica; la respuesta indica si hace falta reiniciar. Requiere la clave de API si esta configurada

### 6.8 Pestana MQTT

Configura las notificaciones remotas via protocolo MQTT. Esta funcionalidad es **completamente opcional**.

| Campo | ID | Valor por defecto | Descripcion |
| ----- | -- | ----------------- | ----------- |
| Enable MQTT | mqtt-enabled | Desmarcada (off) | Activa/desactiva el cliente MQTT. Requiere un broker |
| Broker Host | mqtt-broker | (vacio) | Direccion IP o nombre del broker MQTT (obligatorio si MQTT esta activo) |
| Port | mqtt-port | 1883 | Puerto del broker MQTT (1-65535) |
| Username | mqtt-user | (vacio) | Usuario para autenticacion (opcional) |
| Password | mqtt-pass | (vacio) | Contrasena (opcional). **Solo escritura**: el dispositivo nunca la devuelve; dejar vacio la mantiene y la casilla **Clear stored password** la borra. Se guarda en NVS |
| Topic Prefix | mqtt-topic | `observatory/safety` | Prefijo para los topics MQTT (sin `#` ni `+`, no vacio) |
| Publish Interval (ms) | mqtt-interval | 30000 | Intervalo de publicacion de datos de sensores (5000-86400000) |

Los topics y mensajes se describen en la seccion 9.

**Botones:**

- **Refresh**: recarga la configuracion actual
- **Save**: guarda los cambios (requiere la clave de API si esta configurada)

### 6.9 Pestana OTA (Actualizacion)

Permite actualizar por WiFi sin cable USB el **firmware**, que incluye la interfaz web. Ver la seccion 10 para el procedimiento completo.

| Elemento | Descripcion |
| -------- | ----------- |
| Current Version | Version del firmware instalado (por ejemplo "2.1.2") |
| Firmware image (firmware.bin) + MD5 (opcional) | Selector del `.bin` del firmware y, opcionalmente, su suma MD5 (32 caracteres hexadecimales) para verificar la integridad |
| Upload & Flash firmware | Sube y graba el firmware |
| Filesystem image + MD5 (opcional) | Uso avanzado/heredado: reemplaza la imagen SPIFFS. **No es necesario** para actualizar la interfaz web |
| Upload & Flash filesystem | Sube y graba la imagen SPIFFS (heredado). **La configuracion se conserva** |
| Barra de progreso y estado | Porcentaje de subida y resultado |

> **ADVERTENCIA**: la OTA se **rechaza mientras el techo se esta moviendo**. Con el **kit de puerta**, el reinicio posterior a la actualizacion hace que el kit **cierre el techo** (seccion 7.10). No desconecte la alimentacion durante la actualizacion.

### 6.10 Pestana Backup (Respaldo)

Permite exportar e importar la configuracion del dispositivo (seccion 11).

- **Export Settings**: descarga `alpaca_settings.json` con hardware, seguridad, techo (dome), MQTT y los **nombres** de las redes WiFi. **No incluye secretos**: ni las contrasenas WiFi, ni la contrasena MQTT, ni la clave de API, ni la contrasena del AP
- **Import Settings**: valida el archivo completo; si algun campo es invalido se rechaza todo (HTTP 400 con la lista de campos) y no se aplica nada. Los secretos guardados se conservan salvo que el archivo traiga valores nuevos

---

## 7. Logica de Seguridad y Control del Techo

### 7.1 Maquina de estados (4 estados)

El motor de seguridad utiliza una maquina de 4 estados:

| Estado | Nombre completo | Significado | IsSafe |
| ------ | --------------- | ----------- | ------ |
| **SAFE** | Seguro | Las condiciones son buenas y llevan estables el tiempo configurado | true |
| **TRANSITIONING_TO_UNSAFE** | Transicionando a inseguro | Las condiciones empeoraron. Cuenta atras de *Delay to Close* (periodo de gracia) | **true** (salvo falta de datos) |
| **UNSAFE** | Inseguro | Las condiciones son malas | false |
| **TRANSITIONING_TO_SAFE** | Transicionando a seguro | Las condiciones mejoraron. Cuenta atras de *Delay to Open* | false |

> **Importante**: durante *Delay to Close* (por defecto 120 s) el veredicto **sigue siendo SAFE** (`IsSafe = true`): un fallo breve (un pico de humedad, una nube que pasa) no cierra el techo. Si las condiciones se recuperan antes de que acabe la cuenta atras, el estado vuelve a SAFE sin mas; si persisten, pasa a UNSAFE y el supervisor ordena cerrar (seccion 7.9). Con *Delay to Close* = 0 el cambio es inmediato.
>
> **Sin datos no hay gracia**: si la transicion la causa una metrica con **veto** que se ha vuelto **invalida** (sensor fallido, datos caducados o ausentes) o fallan todos los sensores, el veredicto pasa a UNSAFE **de inmediato**. Una metrica con veto que tiene dato valido pero inseguro (por ejemplo cielo nublado) si respeta el periodo de gracia. `IsSafe` es false en UNSAFE y en TRANSITIONING_TO_SAFE.

**Al arrancar**, el motor de seguridad empieza en UNSAFE hasta que hay datos validos. La **primera evaluacion con datos** tras el arranque fija el estado directamente (todas las metricas relevantes seguras = SAFE, si no UNSAFE) **sin esperar *Delay to Open***; los retardos solo se aplican a las transiciones posteriores. Asi un reinicio nocturno (corte de luz, actualizacion, watchdog) no cierra un techo abierto cuando termina la gracia de arranque de 90 s, siempre que las condiciones sigan siendo seguras.

El **techo nunca se abre solo**: la apertura es siempre una orden explicita (software de astronomia por Alpaca, pulsador local o boton de la interfaz) y esta sujeta a `IsSafe`. El firmware solo cierra automaticamente.

### 7.2 Histeresis: umbrales arm y disarm

La histeresis evita que el sistema oscile rapidamente entre seguro e inseguro cuando un valor meteorologico esta cerca del limite.

**Ejemplo con humedad (arm=85%, disarm=90%):**

```
                                        disarm=90%
                                            |
    100% ─────────────────────────────────── ┤
                                            |
     90% ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ┤ ← la metrica pasa a INSEGURA
                                            |
                    ZONA DE                 |
                    HISTERESIS              |
                    (no cambia estado)      |
                                            |
     85% ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ┤ ← la metrica pasa a SEGURA
                                            |         arm=85%
     80% ─────────────────────────────────── ┤
```

- Si la humedad **sube por encima de 90%**: la metrica se marca como **insegura**
- Si la humedad **baja por debajo de 85%**: la metrica se marca como **segura**
- Si la humedad esta **entre 85% y 90%**: **no cambia** el estado actual

Cuando una metrica pierde su dato valido (sensor fallido u obsoleto) se marca insegura y debe volver a cruzar el umbral *arm* para ser segura de nuevo.

### 7.3 Veto y puntuacion ponderada

Cada metrica activada es de uno de dos tipos:

- **Metrica con veto** (casilla *Veto*): si esta insegura **o no tiene dato valido**, el resultado global es **INSEGURO** de inmediato, sin importar nada mas. Por defecto solo la temperatura del cielo tiene veto.
- **Metrica consultiva** (sin veto): contribuye a una **puntuacion ponderada**:

```
puntuacion = suma(peso_i * estado_seguro_i) / suma(peso_i)
```

Donde `peso_i` es el peso configurado (0.0 a 1.0) de las metricas consultivas con dato valido y `estado_seguro_i` es 1.0 si la metrica esta segura, 0.0 si no. El veredicto instantaneo es **seguro** si ninguna metrica con veto lo impide **y** la puntuacion es **mayor que 0.5** **y** no hay tendencias peligrosas (seccion 7.4). Si solo hay metricas con veto y todas estan seguras, el resultado es seguro.

**Ejemplo con los valores por defecto** (cielo = veto; temperatura, humedad y rocio consultivas con peso 1.0): con temperatura segura, humedad insegura y rocio seguro, la puntuacion es 2/3 = 0.67 > 0.5, por lo que sigue siendo seguro. Pero si el cielo pasa a inseguro (nubes), el veto fuerza INSEGURO aunque las tres metricas restantes esten perfectas.

Una metrica deshabilitada (*Enabled* desmarcada) se ignora por completo. Si **todas** estan deshabilitadas, o ninguna tiene dato valido, el resultado es INSEGURO.

### 7.4 Analisis de tendencias (trend analysis)

Ademas de los umbrales estaticos, el sistema analiza la **velocidad de cambio** de los valores. Esto permite detectar situaciones como nubes o humedad que se acercan rapidamente.

- Se toman 12 muestras repartidas en la **ventana de tendencia** (300 s por defecto, 60-3600 s) y se calcula la pendiente por **minimos cuadrados** usando los tiempos reales de cada muestra
- Hacen falta al menos 3 muestras validas; si no, no hay tendencia (no se fuerza nada)
- Si la **humedad sube** a mas de *Humidity trend threshold* (5.0 %HR/min por defecto), o la **temperatura del cielo sube** a mas de *Sky temperature trend threshold* (1.0 grados C/min por defecto), se **fuerza el veredicto INSEGURO** independientemente de los umbrales individuales
- La tendencia de temperatura ambiente solo se calcula como informacion; no fuerza nada

**Ejemplo:** Si la humedad pasa de 60% a 85% en 3 minutos, la tasa es 8.3%/min, que supera el umbral de 5.0, forzando inseguro.

### 7.5 Sensor fallido u obsoleto = inseguro

- Una lectura es **valida** solo si el sensor no esta en FAILED, el valor es un numero finito en rango fisico y es **reciente**: su antiguedad no supera `max(Sensor stale limit minimum, factor x Measure Interval)` (por defecto max(60 s, 3 x 5 s) = 60 s)
- Una metrica sin dato valido se considera **no segura**. Si es una metrica con veto, fuerza INSEGURO; si es consultiva, simplemente no cuenta en la puntuacion (los sensores restantes siguen operando)
- Si el MLX90614 falla, por tanto, el veto del cielo (activo por defecto) cierra el techo: no se observa a ciegas
- Una lectura fuera del rango fisico del sensor se trata como fallo de lectura

### 7.6 Modo a prueba de fallos (fail-safe)

El resultado es INSEGURO si:

- **todos** los sensores fallan o **todas** las metricas estan deshabilitadas
- una metrica con veto esta insegura o sin dato
- el motor acaba de arrancar (estado inicial UNSAFE) o no hay un veredicto reciente (seccion 7.9)

**Principio fundamental: ante la duda, cerrar el techo.**

### 7.7 Diagrama de la maquina de estados

```
                     condiciones inseguras
                 ┌──────────────────────────────┐
                 │                              │
                 v                              │
    ┌────────────────────┐          ┌───────────┴──────────┐
    │                    │          │                      │
    │       SAFE         │────────>│  TRANSITIONING       │
    │  (IsSafe = true)   │          │  TO_UNSAFE           │
    │                    │<────────│  (contando 120s)     │
    └────────────────────┘          └──────────────────────┘
              ^          condiciones                │
              │          vuelven a                  │ temporizador
              │          ser seguras               │ completado
              │          (se aborta)               │
              │                                    v
    ┌─────────┴──────────┐          ┌──────────────────────┐
    │                    │          │                      │
    │  TRANSITIONING     │<────────│      UNSAFE          │
    │  TO_SAFE           │          │                      │
    │  (contando 1200s)  │────────>│                      │
    │                    │          └──────────────────────┘
    └────────────────────┘            condiciones
              │          condiciones    inseguras
              │          vuelven a      (se aborta)
              │          ser inseguras
              v
       temporizador
       completado
           │
           └──> vuelve a SAFE
```

**Tiempos por defecto:**

- SAFE → UNSAFE: 120 segundos (2 minutos) de gracia (`IsSafe` sigue siendo true durante la cuenta, salvo falta de datos: entonces UNSAFE inmediato)
- UNSAFE → SAFE: 1200 segundos (20 minutos) de espera antes de permitir abrir (no se aplica a la primera evaluacion tras arrancar)

Las transiciones se pueden **abortar**: si durante el conteo las condiciones cambian de vuelta, el estado vuelve al anterior.

### 7.8 Ejemplo practico completo

**Escenario: Noche de observacion con frente nuboso (valores por defecto)**

1. **22:00** - Condiciones claras: temp 12C, humedad 65%, cielo -22C, margen de rocio 7C. El estado lleva 20 minutos seguro

   - Todas las metricas: SEGURAS, estado **SAFE**, `IsSafe = true`. NINA abre el techo con `openshutter`

2. **01:30** - Llegan nubes: el cielo sube a -14C (supera disarm -15C)

   - La metrica del cielo tiene **veto**: el veredicto pasa a INSEGURO aunque las demas esten seguras
   - Estado: **TRANSITIONING_TO_UNSAFE**; `IsSafe` sigue siendo true durante los 120 s de gracia (si el cielo se despeja antes, no ocurre nada)

3. **01:32** - Pasan los 120 segundos y las condiciones no mejoran

   - Estado: **UNSAFE**; `IsSafe = false`
   - El supervisor del techo ve seguridad insegura con el techo abierto y **ordena cerrar** (aviso de la baliza y cierre)
   - Se publica por MQTT `<prefijo>/state` con `{"isSafe":false,...}` (seccion 9)

4. **02:15** - Las nubes pasan: cielo -20C

   - La metrica del cielo vuelve a segura (cruza arm -16C)
   - Estado: **TRANSITIONING_TO_SAFE** → cuenta atras de 1200 s (20 min)

5. **02:35** - A los 20 minutos las condiciones siguen buenas

   - Estado: **SAFE**, `IsSafe = true`. El techo **no se abre solo**: el software de astronomia (o usted) debe enviar la orden de abrir

6. **Variante: subida rapida de humedad** - si en el paso 2 hubiera subido la humedad de 70% a 82% en 2 minutos (6%/min), la **tendencia** (> 5.0) habria forzado INSEGURO aunque la humedad estuviera por debajo del umbral de 90%

### 7.9 Supervisor del techo (cierre automatico, alarma y anulacion)

El techo lo controla una tarea independiente del ESP32 (nucleo 1, ciclo de 10 ms, vigilada por el watchdog de tareas de 5 s). El **supervisor** de esa tarea decide cuando hay que cerrar. Es de **disparo por nivel**: mientras se cumpla la condicion, lo vuelve a intentar; no depende de que ocurra un "evento" de cambio.

**Seguridad efectiva** (lo que ve `IsSafe` de Alpaca y lo que usa el techo):

| Situacion | Seguridad efectiva |
| --------- | ------------------ |
| Veredicto SAFE (tambien durante el periodo de gracia de *Delay to Close*) y con menos de *Safety verdict stale after* (**30 s**) | **safe** |
| Veredicto no SAFE (UNSAFE o TRANSITIONING_TO_SAFE) | unsafe |
| Veredicto SAFE pero **mas antiguo de 30 s** (el bucle de medida se ha parado) | unsafe |
| Aun no hay ningun veredicto, dentro de la **gracia de arranque** (90 s) | unknown (IsSafe = false, pero **no se actua**) |
| Aun no hay veredicto pasada la gracia de arranque | unsafe |

**Cierre automatico:** con seguridad efectiva *unsafe* y sin anulacion activa:

- techo **Open** u **Opening** → ordena cerrar (si estaba abriendo, invierte; con el kit de puerta ver 7.10)
- techo **Closing** → no hace nada, ya cierra
- techo en **Error** → reintenta el cierre segun la causa (tabla siguiente)

Con seguridad efectiva *safe*, o con el techo ya **Closed**, se reinician los contadores de reintento y se borra la alarma.

**Reintentos y alarma por causa del error:**

| Causa del Error | Reintentos automaticos de cierre | Alarma |
| --------------- | -------------------------------- | ------ |
| Position unknown (arranque sin ningun final de carrera activo) | Primer intento **inmediato**; luego cada *Supervisor retry backoff* hasta *Supervisor max close attempts* (3) | "close failed (position unknown)" tras agotar los intentos |
| Timeout (no llego al final de carrera) | Hasta *Supervisor max close attempts*, espaciados *Supervisor retry backoff* (60 s) | "close failed (timeout)" |
| Overcurrent (puente H) | **1** reintento | "overcurrent, retry failed" |
| Otros fallos del driver | ninguno | "driver fault" (inmediata) |
| Ambos finales de carrera activos | ninguno | "both endstops active" |
| Fallo de coherencia (plausibility) | ninguno | "endstop plausibility fault" |
| PARO pulsado | ninguno | "STOP pressed" |
| Techo sin configurar | ninguno | "roof unconfigured" |
| Abortado | Hasta *max close attempts* | "close failed" |

**Alarma:** cuando se levanta, la **baliza parpadea a 1 Hz**, se publica por **MQTT** un mensaje en `<prefijo>/dome/state` cuyo `reason` empieza por `ALARM: ...` (y `ALARM cleared` al borrarse), y la pestana Dome muestra el aviso rojo **ALARM**. La alarma se borra cuando el techo vuelve a Closed, cuando la seguridad vuelve a ser segura, o con una orden manual de cerrar / borrar error.

**Anulacion de seguridad (override):**

- Permite abrir con condiciones inseguras y suspende el cierre automatico mientras esta activa (**uso excepcional**: usted asume el riesgo)
- Se activa en la pestana Dome, en la pestana Devices (Dome > Configuration) o con la accion Alpaca `SetSafetyOverride` (esta ultima requiere la clave de API)
- Vive **solo en RAM**: un reinicio la desactiva. Ademas **caduca** sola tras *Safety override expiry* (30 min por defecto)

**Tras un reinicio con el techo abierto:** la posicion se deduce de los finales de carrera (Open/Closed; sin ninguno activo = "position unknown" y error). La primera evaluacion con datos validos fija el veredicto directamente, sin esperar *Delay to Open* (seccion 7.1): si las condiciones son seguras, el techo abierto **se queda abierto**; si son inseguras, o no hay datos validos al terminar la gracia de arranque de 90 s (por ejemplo un sensor con veto averiado), el supervisor lo **cierra**.

### 7.10 Comportamiento del kit de puerta (sin parada intermedia)

Con `driver_type = 2` el ESP32 solo entrega un **nivel**: ON = abrir, OFF = cerrar. El motor, los finales de recorrido y las fotocelulas son del kit.

- **No se puede parar a mitad de recorrido**: la orden `abortslew` y el pulsador PARO del ESP32 no pueden detener el kit (el pulsador PARO pone el techo en Error y la baliza se apaga, pero el kit sigue). Alpaca responde `abortslew` con un error InvalidOperation ("gate driver cannot stop mid-travel"). Para parar de verdad use la parada del propio kit (la seta de emergencia cableada a su entrada STOP, seccion 3.9)
- Un cambio de orden durante el movimiento invierte el nivel directamente (el kit se encarga de invertir; no hay tiempo muerto de reversa)
- **Cualquier reinicio del ESP32 (incluido OTA, watchdog o corte de alimentacion) suelta el rele y el kit cierra el techo.** Es fail-safe, pero tenga cuidado: no actualice firmware con el telescopio fuera de su posicion de aparcado
- Tras un timeout no hay reintento automatico en la maquina de estados (el supervisor sigue pudiendo reintentar segun 7.9)
- Mientras el techo esta abierto, el nivel ON se mantiene aplicado

### 7.11 Estados del techo y errores

| Estado (ShutterStatus) | Valor | Significado |
| ---------------------- | ----- | ----------- |
| Open | 0 | Final de carrera ABIERTO activo |
| Closed | 1 | Final de carrera CERRADO activo |
| Opening | 2 | Aviso previo o motor en marcha hacia abrir |
| Closing | 3 | Aviso previo o motor en marcha hacia cerrar |
| Error | 4 | Fallo: la causa se ve en la pestana Dome (Error cause) |

El estado inicial se **deduce de los finales de carrera**: solo ABIERTO = Open; solo CERRADO = Closed; ninguno = Error ("position unknown"); ambos = Error ("both endstops active"). En Error no se ejecutan ordenes hasta resolver la causa (por ejemplo, con ambos finales activos o el PARO pulsado, `openshutter` y `closeshutter` responden InvalidOperation); una orden explicita de abrir/cerrar sobre un fallo de driver lo limpia. Con el PARO pulsado, el motor queda parado con prioridad sobre cualquier otra cosa.

### 7.12 Clave de API, que protege y bloqueo 429

Por defecto un dispositivo nuevo **no tiene clave de API** (todo esta abierto y la interfaz avisa). Al configurar una (pestana Hardware, maximo 32 caracteres), se guarda solo su hash SHA-256 en NVS.

**Que requiere clave** (cabecera `X-Api-Key: <clave>` o parametro `apikey`):

- Todo lo que **cambia** la configuracion o el dispositivo: `POST /api/hardware`, `/api/safety`, `/api/dome`, `/api/mqtt`; las ordenes del techo por REST `POST /api/dome/open`, `/close`, `/abort` y `/clear_error`; exportar e importar (`/api/settings/export` y `/import`); OTA (`/api/ota/upload`, `/api/ota/fs`); WiFi (`connect`, `ap`, guardar y borrar redes)
- El formulario de configuracion Alpaca: `POST .../jsondata` y `PUT /management/v1/server/save`
- La accion Alpaca `SetSafetyOverride`

**Que NO requiere clave:**

- Las lecturas (`GET`): estado, sensores, configuracion sin secretos
- **Los miembros ASCOM Alpaca de los dispositivos, incluidos `openshutter`, `closeshutter` y `abortslew` del Dome.** Es intencionado: asi **NINA y otros programas pueden abrir y cerrar el techo** sin gestionar claves. La apertura sigue sujeta a `IsSafe` (y la anulacion de seguridad si requiere clave)

> **Consecuencia**: la clave de API protege la configuracion, no el manejo del techo por Alpaca. Si su red no es de confianza, aisle el dispositivo (VLAN, WiFi de invitados) en lugar de confiar solo en la clave.

**Respuestas de error:** sin clave o con clave incorrecta el dispositivo responde **HTTP 401** (`{"error":"api key required"}`). Tras **5 intentos fallidos** en 60 s, **todas** las autenticaciones (de cualquier cliente) se rechazan durante **30 s** con **HTTP 429** (cabecera `Retry-After` y `retry_after_s` en el cuerpo); la interfaz muestra "Too many failed authentication attempts - wait about 30 s".

> **Si olvida la clave**: ninguna operacion de configuracion funciona sin ella (ni siquiera la importacion de un respaldo). La unica via es borrar la flash completa con la opcion ERASE del Flash Download Tool (seccion 4.8), volver a flashear y reconfigurar. Anote la clave en un lugar seguro.

---

## 8. Integracion ASCOM Alpaca

### 8.1 Que es ASCOM Alpaca

**ASCOM** (Astronomy Common Object Model) es el estandar de comunicacion para equipos astronomicos. Permite que software como N.I.N.A., SGPro o ACP controle telescopios, camaras, cupulas, monitores meteorologicos y otros dispositivos.

**Alpaca** es la version moderna y multiplataforma de ASCOM que funciona a traves de HTTP/REST por red. No requiere instalar drivers COM de Windows. Cualquier dispositivo en la red local puede ser descubierto y utilizado.

> **Estado de validacion**: ConformU 4.0 sobre una placa sin sensores ni driver del techo (firmware 2.1.2): SafetyMonitor, ObservingConditions y Dome sin errores, avisos ni incidencias, y protocolo Alpaca correcto en los tres. **Aun no se ha validado con los sensores ni con el techo real**: ejecute ConformU contra los tres dispositivos con su hardware conectado antes de confiar en el sistema (seccion 8.8).

### 8.2 Descubrimiento UDP (puerto 32227) y dispositivos

El ESP32 escucha en el puerto UDP **32227** para peticiones de descubrimiento ASCOM. Cuando un programa compatible envia un broadcast de descubrimiento, el ESP32 responde con su puerto HTTP (80). El servidor HTTP de ASCOM opera en el puerto **80**.

**Endpoint de management:**

```
GET http://<IP>/management/v1/configureddevices
```

Devuelve los tres dispositivos, cada uno con numero 0 y un **UniqueID estable** (no cambia entre reinicios ni se sobrescribe al importar):

| Dispositivo | Tipo ASCOM | Version de interfaz |
| ----------- | ---------- | ------------------- |
| SafetyMonitor | `safetymonitor` | **3** |
| Dome (techo) | `dome` | **3** |
| ObservingConditions | `observingconditions` | **2** |

**Los dispositivos arrancan desconectados.** Como manda la especificacion, los miembros que dependen del dispositivo (por ejemplo `issafe`, `temperature`, `shutterstatus`, `openshutter`) responden el error ASCOM "Device is not connected" hasta que el cliente envia `PUT .../connected` con `Connected=true` (o `PUT .../connect`). Programas como NINA lo hacen automaticamente al pulsar "Conectar". `connecting` devuelve siempre false (la conexion es inmediata). Los miembros comunes de informacion (`name`, `description`, `driverinfo`, `driverversion`, `interfaceversion`, `supportedactions`, `connected`) funcionan sin conectar.

### 8.3 Miembros comunes

Todos los dispositivos implementan: `connected` (GET/PUT), `connect`, `disconnect`, `connecting`, `description`, `driverinfo`, `driverversion` (la version del firmware, por ejemplo 2.1.0), `interfaceversion`, `name`, `supportedactions`, `action`, `devicestate` (la marca de tiempo `TimeStamp` solo se incluye si el reloj del ESP32 esta en hora; se pone en hora por NTP, ver `ntp_server` en la seccion 6.5) y `commandblind` / `commandbool` / `commandstring`, que devuelven **NotImplemented**.

Los errores usan los numeros ASCOM estandar (positivos): 0x400 NotImplemented, 0x401 InvalidValue, 0x402 ValueNotSet, 0x407 NotConnected, 0x40B InvalidOperation, 0x40C ActionNotImplemented. Los miembros desconocidos devuelven HTTP 400.

### 8.4 Dispositivo SafetyMonitor

Tipo ASCOM: `safetymonitor`, InterfaceVersion **3**.

**Miembro principal:**

```
GET http://<IP>/api/v1/safetymonitor/0/issafe
```

Devuelve `true` si la seguridad **efectiva** es segura: estado SAFE del motor de seguridad **y** veredicto reciente (< 30 s) (seccion 7.9). Falso en cualquier otro caso (incluyendo la gracia de arranque, las transiciones, un sensor fallido o datos obsoletos).

`devicestate` devuelve `IsSafe`. Este es el endpoint que los programas de automatizacion consultan periodicamente para decidir si mantener el techo abierto.

### 8.5 Dispositivo Dome (techo)

Tipo ASCOM: `dome`, InterfaceVersion **3**. Solo implementa la **cortina (shutter)**: no hay azimut ni altitud.

| Miembro | Comportamiento |
| ------- | -------------- |
| `cansetshutter` | true |
| `cansetazimuth`, `cansetaltitude`, `cansetpark`, `canpark`, `canfindhome`, `canslave`, `cansyncazimuth` | false |
| `shutterstatus` | 0 Open, 1 Closed, 2 Opening, 3 Closing, 4 Error |
| `slewing` | true mientras Opening o Closing |
| `slaved` | siempre false. `PUT slaved=false` se acepta; `slaved=true` devuelve NotImplemented |
| `athome`, `atpark` | false |
| `openshutter` | Abre el techo. Error InvalidOperation si las condiciones no son seguras (y no hay anulacion), si el techo esta sin configurar, en fallo (ambos finales activos o PARO pulsado) o si esta ocupado |
| `closeshutter` | Cierra el techo (mismos errores salvo la comprobacion de seguridad) |
| `abortslew` | Para el movimiento con el **puente H** (el techo pasa a Error "aborted"). Con el **kit de puerta**: error InvalidOperation ("gate driver cannot stop mid-travel") |
| `azimuth`, `altitude`, `slewtoazimuth`, `slewtoaltitude`, `park`, `setpark`, `findhome`, `synctoazimuth` | **NotImplemented** |
| `supportedactions` / `action` | Acciones propias: `SetSafetyOverride` (parametro True/False; **requiere clave de API**), `GetSafetyOverride` y `ClearError` (borra el estado Error: el techo deduce su posicion de los finales de carrera; **no puede mover el motor**, por eso no requiere clave, igual que `openshutter` / `closeshutter` / `abortslew`; devuelve como texto el resultado `accepted`, `noop`, ...) |
| `devicestate` | ShutterStatus, Slewing, AtHome, AtPark |

### 8.6 Dispositivo ObservingConditions

Tipo ASCOM: `observingconditions`, InterfaceVersion **2**. Una propiedad esta **implementada solo si hay un sensor registrado que la mida**; las demas devuelven **NotImplemented**.

| Propiedad | Endpoint (`/api/v1/observingconditions/0/...`) | Sensor | Unidad |
| --------- | ---------------------------------------------- | ------ | ------ |
| Temperature | `temperature` | BME280 | Celsius |
| Humidity | `humidity` | BME280 | % |
| Pressure | `pressure` | BME280 | hPa |
| DewPoint | `dewpoint` | BME280 (calculado, Magnus) | Celsius |
| SkyTemperature | `skytemperature` | MLX90614 (corregido) | Celsius |
| CloudCover | `cloudcover` | MLX90614 (estimado) | % |
| SkyBrightness | `skybrightness` | TSL2591 (**solo si esta activado**) | lux |
| SkyQuality | `skyquality` | TSL2591 (**solo si esta activado**) | mag/arcsec2 (SQM) |

**Propiedades NotImplemented:** WindSpeed, WindGust, WindDirection (no hay anemometro), RainRate (no hay sensor de lluvia), StarFWHM, y `refresh`. Con el TSL2591 desactivado, SkyBrightness y SkyQuality tambien son NotImplemented.

Otros miembros: `averageperiod` (GET: 0; PUT solo acepta 0 = instantaneo, otro valor da InvalidValue), `sensordescription` y `timesincelastupdate` (con parametro `SensorName`; vacio = la lectura mas reciente de cualquier sensor). Solo se declaran implementadas las magnitudes de los sensores que se han detectado (al arrancar o al reconectar); las de un sensor ausente devuelven NotImplemented. Un sensor detectado pero sin lectura valida devuelve el error ASCOM **ValueNotSet** (no un 0), y `timesincelastupdate` devuelve -1 si nunca hubo lectura valida. `devicestate` lista solo las propiedades implementadas.

> **Nota sobre el SQM**: el SkyQuality del TSL2591 es una **estimacion no calibrada** (se calcula a partir de lux con la referencia estandar de 108000 lux = 0 mag/arcsec2 mas el *SQM calibration offset* de la pestana Hardware). Calibrelo contra un SQM de referencia si necesita valores cientificos.

### 8.7 Configuracion en N.I.N.A.

1. Abrir N.I.N.A.
2. Ir a **Equipo** (Equipment)
3. Para el monitor de seguridad (**Equipo → Seguridad**, Safety Monitor):
   - Desplegar la lista de drivers
   - Seleccionar **ASCOM Alpaca SafetyMonitor** (los dispositivos Alpaca descubiertos aparecen bajo el apartado Alpaca; si no aparece, pulsar **Discover** o "Choose Alpaca Device")
   - El ESP32 deberia aparecer en la lista de dispositivos descubiertos
   - Seleccionar y conectar
4. Para el techo (**Equipo → Cupula**, Dome):
   - Mismo proceso, seleccionando el dispositivo **Dome** del ESP32
   - Conectar. N.I.N.A. podra abrir y cerrar la cortina; como `CanSlave` es false y no hay azimut, deje desactivada cualquier opcion de seguimiento/sincronizacion con el telescopio
5. Para las condiciones meteorologicas (**Equipo → Condiciones / Weather**, ObservingConditions):
   - Mismo proceso, seleccionando **ObservingConditions** y conectar
6. En la configuracion de la secuencia, habilitar la comprobacion de seguridad

> **Importante**: N.I.N.A. enviara `openshutter` por Alpaca **sin clave de API** (los miembros de los dispositivos no la requieren); la apertura queda sujeta a `IsSafe`. Si `IsSafe` es false, la orden falla con InvalidOperation.

### 8.8 Verificacion con ConformU y otros programas

**ConformU** es la herramienta oficial de conformidad ASCOM (incluida con la ASCOM Platform 7). **Se recomienda ejecutarla** contra los tres dispositivos (SafetyMonitor, Dome y ObservingConditions): en ConformU elija "Alpaca" como tipo, seleccione el dispositivo descubierto y lance la prueba de conformidad. **Preparacion:** haga la prueba con el techo **sin motor conectado** (o con el motor desconectado), porque la prueba del Dome ejecuta `openshutter`/`closeshutter`.

**SGPro (Sequence Generator Pro):** Equipment Profile → Safety Monitor → seleccionar **ASCOM Alpaca**, descubrir el dispositivo y conectar; idem Observing Conditions. Configurar las acciones de seguridad en la secuencia (pausa, park, etc.)

**Otros programas (ACP, etc.):**

1. Si soporta Alpaca nativo, buscar la opcion de descubrimiento Alpaca
2. Si solo soporta ASCOM COM clasico, necesitara instalar el **ASCOM Platform** (https://ascom-standards.org) y crear un perfil Alpaca
3. En ASCOM Diagnostics (incluido en el Platform), puede verificar la conexion: Choose → seleccionar tipo de dispositivo; si no aparece, pulsar "NEW ALPACA DEVICE" e introducir la IP y puerto (80) del ESP32

### 8.9 Solucion de problemas de descubrimiento ASCOM

| Problema | Solucion |
| -------- | -------- |
| El dispositivo no aparece en el descubrimiento | Verificar que el PC y el ESP32 estan en la **misma subred** WiFi |
| Firewall bloquea el descubrimiento | Abrir el puerto **UDP 32227** en el firewall de Windows |
| Timeout de conexion | Verificar que el ESP32 esta encendido y conectado a WiFi (LED fijo) |
| "Device is not connected" | Primero hay que pulsar "Connect" en el software ASCOM (los dispositivos arrancan desconectados) |
| Multiples dispositivos con la misma IP | Asignar una IP fija al ESP32 en su router (reserva DHCP) |
| `openshutter` da InvalidOperation | `IsSafe` es false, el techo esta sin configurar (`driver_type = 0`) o en fallo: revise la pestana Dome |

---

## 9. MQTT - Notificaciones Remotas

### 9.1 Que es MQTT y para que sirve aqui

**MQTT** (Message Queuing Telemetry Transport) es un protocolo ligero de mensajeria tipo publicador/suscriptor, muy usado en IoT y domotica.

En este proyecto, MQTT es **completamente opcional** y sirve para:

- Recibir notificaciones cuando cambia el estado de seguridad o el estado del techo (incluida la **alarma** del supervisor)
- Saber si el dispositivo esta vivo (`status` con "ultima voluntad")
- Monitorizar valores de sensores desde otros sistemas (Home Assistant, Node-RED, etc.)
- Registrar historicos de datos meteorologicos

### 9.2 Configuracion del broker

Necesita un broker MQTT en su red. Opciones comunes:

- **Mosquitto** (gratuito, se instala en cualquier PC o Raspberry Pi)
- **Broker integrado en Home Assistant**
- **Servicios cloud**: HiveMQ, CloudMQTT (con limitaciones gratuitas)

Configurar en la pestana MQTT (seccion 6.8) la IP del broker, puerto y credenciales si las hay. La conexion no usa TLS.

**Comportamiento del cliente:** solo intenta conectar cuando hay WiFi; usa tiempos de espera de 2 s para no bloquear el resto del firmware; si la conexion falla reintenta con una espera creciente de 5 s hasta 60 s. El identificador de cliente es `<hostname>_<4 hex>`. El buffer de mensajes es de 1024 bytes.

### 9.3 Topics publicados

Con el topic_prefix por defecto `observatory/safety`:

| Topic completo | Retenido | Cuando se publica | Contenido |
| -------------- | -------- | ----------------- | --------- |
| `observatory/safety/status` | **Si** | `online` al conectar; `offline` lo publica el broker si el dispositivo desaparece (**LWT**, ultima voluntad) | Texto plano `online` / `offline` |
| `observatory/safety/state` | **Si** | Al cambiar la **seguridad efectiva** (la misma que devuelve `IsSafe` de Alpaca), tambien por el fin de la gracia de arranque o por datos caducados, y de nuevo tras cada reconexion MQTT | `{"isSafe":true,"verdict":"safe","reason":"All metrics safe"}`; `verdict` es `safe`, `unsafe` o `unknown` (gracia de arranque / aun sin veredicto: `isSafe` false) |
| `observatory/safety/dome/state` | **Si** | En cada cambio de estado del techo y al levantarse o borrarse una alarma | `{"state":1,"name":"Closed","reason":"endstop"}` |
| `observatory/safety/sensors` | No | Cada `publish_interval_ms` | JSON con la salud y los valores de todos los sensores |

> **Nota (version 2.1.0)**: los topics `sensors/<nombre>/health` de versiones anteriores **ya no se publican**; la salud de cada sensor va dentro del mensaje `sensors`. El mensaje `state` se vuelve a publicar al reconectar con el broker; `dome/state` solo se publica cuando hay conexion en el momento del cambio y no se repite hasta el siguiente cambio; use `status` (retenido) para saber si el dispositivo esta vivo y consulte la API REST (`/api/dome`) si necesita el estado actual del techo.

### 9.4 Formato de los mensajes JSON

**Mensaje de seguridad (`/state`):**

```json
{
    "isSafe": true,
    "verdict": "safe",
    "reason": "All metrics safe"
}
```

`isSafe` es la seguridad **efectiva** (seccion 7.9), exactamente el valor que ve Alpaca en `IsSafe`: incluye la comprobacion de datos recientes y la gracia de arranque. `verdict` es `safe`, `unsafe` o `unknown`; `reason` es un texto corto (`Safe (close delay running)`, `Unknown (boot grace or no safety verdict yet)`, `Unsafe (safety data stale)`, `Unsafe (open delay running)`, `Unsafe (sensor data missing or invalid)`, `Unsafe (safety threshold exceeded)`).

**Mensaje del techo (`/dome/state`):**

```json
{
    "state": 1,
    "name": "Closed",
    "reason": "endstop"
}
```

`state`: 0 Open, 1 Closed, 2 Opening, 3 Closing, 4 Error (mismos valores que `shutterstatus` de Alpaca). `reason` es el motivo textual del cambio (por ejemplo `command`, `endstop`, `STOP pressed`, `move timeout`). Cuando el supervisor levanta una alarma, el `reason` es `ALARM: <causa>` (por ejemplo `ALARM: close failed (timeout)`), y `ALARM cleared` cuando se borra.

**Mensaje de sensores (`/sensors`):**

```json
{
    "overall": "OK",
    "bme280":   { "temperature": 15.30, "humidity": 62.5, "pressure": 1013.2, "dewpoint": 7.80,
                  "health": "OK", "total_reads": 1234, "failed_reads": 0 },
    "mlx90614": { "ambient_temp": 14.9, "object_temp": -21.9, "sky_temp": -21.40, "cloud_cover": 0.0,
                  "noise_db": 0.30, "health": "OK", "total_reads": 1234, "failed_reads": 0 },
    "sensors": [
        { "name": "BME280", "health": "OK", "age_ms": 2100,
          "values": { "temperature": 15.30, "humidity": 62.50, "pressure": 1013.20, "dewpoint": 7.80 } },
        { "name": "MLX90614", "health": "OK", "age_ms": 2100,
          "values": { "sky_temp": -21.40, "cloud_cover": 0.00 } }
    ]
}
```

El array `sensors` es la forma generica (una entrada por sensor registrado, con `age_ms` y los `values` que mide; un valor sin lectura valida es `null`); si el TSL2591 esta activado aparece como otra entrada con `sky_brightness` (lux) y `sky_quality` (mag/arcsec2). Los objetos `bme280` y `mlx90614` son la forma "heredada", mantenida por compatibilidad.

### 9.5 Ejemplo con Mosquitto

Instalar Mosquitto y suscribirse a todos los topics del observatorio:

```bash
# Instalar Mosquitto (ejemplo en Ubuntu/Raspberry Pi)
sudo apt install mosquitto mosquitto-clients

# Suscribirse a todos los topics
mosquitto_sub -h localhost -t "observatory/safety/#" -v
```

Vera mensajes como:

```
observatory/safety/status online
observatory/safety/state {"isSafe":true,"verdict":"safe","reason":"All metrics safe"}
observatory/safety/dome/state {"state":0,"name":"Open","reason":"endstop"}
observatory/safety/sensors {"overall":"OK","bme280":{...},"mlx90614":{...},"sensors":[...]}
```

### 9.6 Integracion con Home Assistant (ejemplo)

Agregar al archivo `configuration.yaml`:

```yaml
mqtt:
  binary_sensor:
    - name: "Observatorio en linea"
      state_topic: "observatory/safety/status"
      payload_on: "online"
      payload_off: "offline"
      device_class: connectivity

  sensor:
    - name: "Observatorio Seguro"
      state_topic: "observatory/safety/state"
      value_template: "{{ 'Seguro' if value_json.isSafe else 'Inseguro' }}"

    - name: "Techo Observatorio"
      state_topic: "observatory/safety/dome/state"
      value_template: "{{ value_json.name }}"

    - name: "Temperatura Observatorio"
      state_topic: "observatory/safety/sensors"
      value_template: "{{ value_json.bme280.temperature }}"
      unit_of_measurement: "C"

    - name: "Humedad Observatorio"
      state_topic: "observatory/safety/sensors"
      value_template: "{{ value_json.bme280.humidity }}"
      unit_of_measurement: "%"

    - name: "Temperatura Cielo"
      state_topic: "observatory/safety/sensors"
      value_template: "{{ value_json.mlx90614.sky_temp }}"
      unit_of_measurement: "C"
```

Una automatizacion que envie una notificacion cuando el `reason` de `dome/state` empiece por `ALARM` le avisa de que el techo no ha podido cerrarse.

---

## 10. Actualizacion de Firmware por OTA

### 10.1 Cuando actualizar

Actualice el firmware cuando:

- Se publique una nueva version con mejoras o correcciones
- Se le indique que hay un parche de seguridad

Puede comprobar la version actual en la pestana **OTA** de la interfaz web.

### 10.2 Procedimiento paso a paso

1. **Compruebe que el techo esta quieto y, con el kit de puerta, en una situacion segura**: la OTA se rechaza mientras el techo se mueve, y con el kit de puerta el reinicio final hace que el techo se cierre (seccion 7.10)
2. **Hacer un respaldo**: Vaya a la pestana **Backup** y pulse **Export Settings** (ver seccion 6.10)
3. Vaya a la pestana **OTA**
4. Verifique la **version actual** que aparece en pantalla
5. En **Firmware image**, pulse **Seleccionar archivo** y elija el nuevo `firmware.bin`. Opcionalmente escriba su suma **MD5** (32 caracteres hexadecimales): si no coincide, la actualizacion se rechaza
6. Pulse **Upload & Flash firmware**
7. Espere a que la barra de progreso llegue al 100%
8. El ESP32 se reiniciara automaticamente
9. La pagina web se recargara tras unos 10 segundos
10. Verifique la nueva version en la pestana OTA
11. La interfaz web viene dentro de `firmware.bin`: no hace falta subir nada mas. Si ve la interfaz antigua, recargue la pagina (el navegador revalida la interfaz en cada carga)

Si hay una clave de API configurada, introduzcala antes en el campo **API key (this browser)** de la parte superior de la interfaz.

### 10.3 Imagen del sistema de archivos (heredado, uso avanzado)

La interfaz web ya **no** esta en el sistema de archivos: se actualiza con `firmware.bin` (seccion 10.2) y **no es necesario** subir ninguna imagen del sistema de archivos. El endpoint `POST /api/ota/fs` y el apartado **Filesystem image** de la pestana OTA siguen existiendo solo como opcion avanzada: sustituyen la particion SPIFFS (que solo contiene `/config.json` y `/settings.json`). Antes de sustituirla, el firmware **guarda `/config.json` y `/settings.json` y los restaura** al terminar; las redes WiFi, la clave de API, las contrasenas y la identidad del Dome estan en NVS y no se tocan. Aun asi, exporte un respaldo antes. (Los archivos de configuracion de mas de 16 KB no se conservan; no es el caso normal.) La subida por OTA se rechaza mientras el techo se mueve.

### 10.4 Precauciones importantes

- La imagen de firmware debe ser `firmware.bin` (incluye la interfaz web); en el apartado **Firmware image** de la pestana OTA
- **No desconecte la alimentacion** durante la actualizacion
- El ESP32 tiene **doble particion OTA** (app0 + app1): si la nueva version falla al arrancar, el sistema puede volver a la version anterior
- Solo se admite **una actualizacion a la vez**; una segunda se rechaza con HTTP 409
- Con el **kit de puerta**, el reinicio de la OTA cierra el techo

### 10.5 Que hacer si la actualizacion falla

| Situacion | Solucion |
| --------- | -------- |
| "api key required" (401) / "too many failed attempts" (429) | Escriba la clave de API correcta en el campo superior; tras un 429 espere unos 30 s |
| "roof is moving, OTA refused" (409) | Espere a que el techo se detenga y reintente |
| "another update is in progress" (409) | Ya hay una actualizacion en curso; espere o reinicie el dispositivo |
| Progreso se detiene al 0% | Verificar que el archivo es un .bin valido de ESP32 |
| "not an ESP32 firmware image (bad magic byte)" | El archivo no es un firmware ESP32 valido (debe empezar con el byte 0xE9) |
| "invalid X-Update-MD5" o error de MD5 | El MD5 debe tener 32 caracteres hexadecimales y coincidir con el archivo |
| Error de tamano | El firmware es demasiado grande para la particion (max 1.5 MB) |
| El ESP32 no arranca tras OTA | Reconectar por cable serial y re-flashear (seccion 4) |
| Se perdio la configuracion | Restaurar desde el respaldo JSON (seccion 11) |

---

## 11. Respaldo y Restauracion

### 11.1 Exportar configuracion

1. Ir a la pestana **Backup**
2. Pulsar **Export Settings**
3. Se descargara automaticamente un archivo `alpaca_settings.json`
4. Guardar este archivo en un lugar seguro

El archivo contiene la configuracion **sin secretos**:

- Hardware (pines I2C, direcciones, hostname, TSL2591, offset SQM)
- Seguridad (umbrales, veto, pesos, tiempos, tendencias, limites de datos obsoletos)
- Techo / dome (tipo de driver, pines, tiempos, supervisor)
- MQTT (broker, usuario, prefijo, intervalo)
- Nombres de las redes WiFi y su prioridad

**No se exportan** las contrasenas WiFi, la contrasena MQTT, la clave de API ni la contrasena del AP (el archivo lo indica con `"secrets_included": false`). El identificador unico del Dome (`unique_id`) aparece solo como informacion y **nunca se importa**.

### 11.2 Importar configuracion

1. Ir a la pestana **Backup**
2. Seleccionar un archivo `.json` previamente exportado
3. Pulsar **Import Settings** (requiere la clave de API si esta configurada)
4. El sistema **valida todo el archivo** antes de aplicar nada: debe contener al menos una seccion conocida (`hardware`, `dome`, `safety`, `mqtt` o `wifi_networks`). Si algun campo es invalido, se rechaza todo con HTTP 400 y la lista de campos que fallan
5. Si es valido, la configuracion se aplica y se guarda; la respuesta indica si **hace falta reiniciar** (cambios de driver, pines, hostname o TSL2591)

Las redes WiFi importadas conservan la contrasena almacenada si el SSID ya existia. Los secretos guardados (clave de API, contrasena MQTT...) se mantienen salvo que el archivo traiga valores nuevos (por ejemplo `api_key`, `ap_password` en `hardware`, `password` en `mqtt` o `wifi_networks`).

### 11.3 Estructura del archivo JSON

```json
{
    "schema_version": 2,
    "secrets_included": false,
    "hardware": {
        "i2c_sda": 22,
        "i2c_scl": 21,
        "bme280_addr": 118,
        "mlx90614_addr": 90,
        "tsl2591_enabled": false,
        "wifi_led_pin": 23,
        "measure_interval_ms": 5000,
        "hostname": "alpaca_esp32",
        "sqm_offset": 0.0
    },
    "dome": {
        "driver_type": 1,
        "endstop_open_pin": 32,
        "endstop_close_pin": 33,
        "endstop_active_low": false,
        "hb_rpwm_pin": 25, "hb_lpwm_pin": 26, "hb_en_pin": 27,
        "hb_is_r_pin": 34, "hb_is_l_pin": 35,
        "hb_pwm_freq": 20000, "hb_ramp_ms": 1500, "hb_max_duty_pct": 100,
        "hb_overcurrent_raw": 2500, "hb_blanking_ms": 300,
        "gate_pin": 25, "gate_active_low": true,
        "button_open_pin": 39, "button_close_pin": 36, "button_stop_pin": 4,
        "beacon_pin": 13, "beacon_active_high": true,
        "move_timeout_ms": 60000, "reversal_ms": 1500, "debounce_ms": 40,
        "retry_pause_ms": 1500, "prewarn_ms": 3000, "min_travel_ms": 5000,
        "endstop_release_ms": 5000, "override_expiry_s": 1800,
        "stale_safety_ms": 30000, "boot_grace_ms": 90000,
        "supervisor_backoff_ms": 60000, "supervisor_max_attempts": 3,
        "unique_id": "..."
    },
    "safety": {
        "temperature": { "arm": 1.0, "disarm": 0.0, "weight": 1.0, "enabled": true, "veto": false },
        "sky_temp":    { "arm": -16.0, "disarm": -15.0, "weight": 1.0, "enabled": true, "veto": true },
        "humidity":    { "arm": 85.0, "disarm": 90.0, "weight": 1.0, "enabled": true, "veto": false },
        "dew_margin":  { "arm": 6.0, "disarm": 5.0, "weight": 1.0, "enabled": true, "veto": false },
        "delay_to_open_s": 1200.0,
        "delay_to_close_s": 120.0,
        "trend_window_s": 300.0,
        "trend_threshold": 5.0,
        "sky_trend_threshold": 1.0,
        "stale_min_ms": 60000,
        "stale_interval_factor": 3
    },
    "mqtt": {
        "enabled": false,
        "broker": "",
        "port": 1883,
        "username": "",
        "topic_prefix": "observatory/safety",
        "publish_interval_ms": 30000
    },
    "wifi_networks": [
        { "ssid": "MiRedWiFi", "priority": 0 }
    ]
}
```

> **Nota sobre las direcciones I2C**: En el JSON se almacenan como numeros decimales (118 = 0x76, 90 = 0x5A). El ejemplo muestra el techo con `driver_type = 1`; el valor de fabrica es 0.

> **Nota sobre `/config.json`**: el dispositivo guarda internamente `/config.json` (esquema 2) con las mismas secciones. Si ese archivo se dana o es ilegible, el arranque usa los valores de fabrica, lo conserva como `/config.bad.json` y lo avisa en la interfaz.

### 11.4 Edicion manual del archivo de configuracion

Puede editar el archivo JSON con cualquier editor de texto (Notepad++, Visual Studio Code, etc.) antes de importarlo. Esto es util para:

- Preparar configuraciones para multiples dispositivos
- Cambiar valores sin acceder a la interfaz web
- Hacer modificaciones masivas

Asegurese de mantener la estructura JSON valida (verificar con un validador online si es necesario). Cualquier valor fuera de rango o pines en conflicto hara que la importacion se rechace entera.

---

## 12. Solucion de Problemas

### 12.1 El ESP32 no arranca

**Sintomas**: No hay salida en el monitor serial, LED de la placa no parpadea.

| Causa probable | Solucion |
| -------------- | -------- |
| Cable USB solo de carga | Probar con un cable diferente que transmita datos |
| Fuente de alimentacion insuficiente | Usar fuente USB de al menos 1A; con el cableado final, comprobar que el buck da 5.1 V estables |
| Firmware no grabado correctamente | Re-flashear siguiendo la seccion 4 |
| Placa defectuosa | Verificar con otro ESP32 si esta disponible |

### 12.2 No aparece la red WiFi del AP

**Sintomas**: El ESP32 arranca pero no aparece la red "alpaca_esp32" en la lista WiFi, o pide contrasena.

| Causa probable | Solucion |
| -------------- | -------- |
| Ya tiene credenciales WiFi almacenadas | El ESP32 intenta conectarse primero a las redes almacenadas. Mantener BOOT 3 segundos para forzar AP |
| El SSID del AP es el **hostname** | Si cambio el hostname, la red se llama asi. Verificar en el monitor serial cual es el SSID del AP (`# WiFiManager: AP started, SSID: ...`) |
| El AP pide contrasena | Los dispositivos de fabrica usan WPA2 con la contrasena **`alpaca-setup`** (o la que haya configurado). Los dispositivos migrados desde la v2.0 tienen el AP abierto |
| Interferencia WiFi | Acercarse al ESP32 con el dispositivo movil |
| El portal cautivo no se abre solo | Abra manualmente `http://192.168.4.1/setup` |

### 12.3 No se conecta a mi red WiFi

**Sintomas**: Al intentar conectar desde la pestana WiFi, falla la conexion.

| Causa probable | Solucion |
| -------------- | -------- |
| Red de 5 GHz | El ESP32 **solo soporta WiFi de 2.4 GHz**. Verificar que su red transmite en 2.4 GHz |
| Contrasena incorrecta o fuera de rango | Verificar mayusculas/minusculas; debe tener 8-63 caracteres (o estar vacia para redes abiertas) |
| Red oculta | Las redes ocultas no aparecen en el escaneo. Escribir el SSID manualmente |
| Canal WiFi no soportado | El ESP32 soporta canales 1-13. Canal 14 no esta soportado |
| Demasiados dispositivos en la red | Algunos routers limitan el numero de clientes. Verificar la configuracion del router |
| Se cae la WiFi durante el funcionamiento | Es normal que reintente solo (5 s a 60 s). El cierre automatico del techo sigue funcionando sin red. Mejore la senal si ocurre a menudo |

### 12.4 Los sensores aparecen como FAILED

**Sintomas**: En la pestana Status, uno o varios sensores muestran "FAILED" (rojo).

| Causa probable | Solucion |
| -------------- | -------- |
| Cableado incorrecto | Verificar las conexiones SDA, SCL, VCC, GND segun seccion 3.4 |
| Voltaje incorrecto | Los sensores deben estar a **3.3V**, no a 5V |
| Direccion I2C incorrecta | BME280: verificar que SDO esta a GND (direccion 0x76). Ajustar en pestana Hardware si es 0x77 |
| TSL2591 activado pero no conectado | Desmarque *TSL2591 SQM sensor* o conecte el sensor (direccion 0x29) |
| Sensor defectuoso | Probar con otro modulo sensor |
| Cables demasiado largos | Cables I2C mayores de 1-2 m pueden causar errores. Acortar, usar par trenzado apantallado o un extensor P82B715 |
| Pull-ups inadecuados | Verificar que los modulos breakout tienen resistencias pull-up. Si usa sensores sin placa, agregar 4.7K a SDA y SCL hacia 3.3V |
| Interferencia del motor | Separe los cables I2C de los del motor y use un punto en estrella para las masas (seccion 3.3) |

> **Nota**: El sistema intenta reconectar los sensores fallidos automaticamente cada 10 segundos y recupera el bus I2C si queda bloqueado. Con la configuracion de fabrica, **un fallo del MLX90614 (veto del cielo) hace que el sistema se declare INSEGURO**.

### 12.5 La interfaz web no carga

**Sintomas**: Al acceder a `http://<IP>/setup` aparece error 404 o pagina en blanco.

| Causa probable | Solucion |
| -------------- | -------- |
| Firmware incompleto o danado (la interfaz va dentro del firmware) | Re-flashear `firmware.bin` en la direccion 0x10000 (seccion 4) o subirlo por OTA (seccion 10) |
| IP incorrecta | Verificar la IP en el monitor serial o usar mDNS: `http://alpaca-esp32.local/setup` |
| Cache del navegador | Ya no suele ser necesario (el navegador revalida la interfaz en cada carga), pero Ctrl+Shift+R es inofensivo |
| Interfaz antigua tras actualizar | Confirme que la version del firmware en la pestana OTA es la nueva; la interfaz se actualiza con `firmware.bin` (no hay `spiffs.bin`). Si no, repita la OTA o el flasheo del firmware |

### 12.6 El techo no actua

**Sintomas**: El techo no se abre/cierra aunque se ordena.

| Causa probable | Solucion |
| -------------- | -------- |
| Estado **Error** con causa `unconfigured` | `driver_type = 0` (valor de fabrica o tras un borrado completo de la flash). En la pestana Dome elija el driver, confirme el cambio, guarde y **reinicie** |
| Pines incorrectos | Verificar en la pestana Dome que los pines coinciden con el cableado fisico (seccion 3.2) |
| `openshutter` rechazado (InvalidOperation) | `IsSafe` es false (ver 12.10), el techo esta en fallo (ambos finales activos o PARO pulsado) o esta ocupado |
| Polaridad de los finales de carrera mal configurada | Si ambos finales aparecen activos en reposo, el estado es Error "both endstops active". Compruebe *Endstop Active Low* (seccion 6.7): con NC a GND + pull-up debe estar **desmarcada** |
| Puente H: motor sin movimiento | Compruebe alimentacion de 12 V y fusibles, la seta de emergencia, que EN (GPIO27) pase a ALTO al mover, y el sentido (RPWM = abrir, LPWM = cerrar) |
| Puente H: nivel logico | Alimente el VCC del IBT-2 con 3.3 V (seccion 3.6) |
| Kit de puerta: no reacciona | Compruebe el modulo rele activo-BAJO (seccion 3.9.1), *Output polarity* (Active LOW) y que COM/NO esten como contacto seco en la entrada correcta |
| Kit de puerta: el techo "se cierra solo" tras un reinicio | Es el comportamiento del kit: un reinicio del ESP32 suelta el rele (seccion 7.10) |
| Estado TRANSITIONING_TO_SAFE en el motor de seguridad | La apertura requiere SAFE; mientras cuenta *Delay to Open* `IsSafe` es false |

### 12.7 Fallos del techo (Error), alarma y coherencia de finales de carrera

La pestana Dome muestra el **motivo** (Reason) y la **causa** (Error cause). Causas comunes:

| Reason / causa | Significado | Que hacer |
| -------------- | ----------- | --------- |
| `endstop reached too fast` (plausibility) | Se alcanzo el final de destino antes de *Min travel time* | Cable o final de carrera defectuoso, o un recorrido realmente corto: ajuste *Min travel time* |
| `start endstop not released` (plausibility) | El final de partida no se libero en *Start endstop release time* | El motor no mueve el techo, el final esta mal montado o la polaridad esta invertida |
| `open endstop active while closed` / `closed endstop active while open` | Con el techo en reposo se activa el final opuesto | Cable defectuoso o techo movido a mano |
| `both endstops active` | Ambos finales activos a la vez | Polaridad invertida, cortocircuito o cableado; el techo no se movera hasta resolverlo |
| `position unknown` | Ningun final activo al arrancar (techo a medio camino) | Mueva el techo con la orden Cerrar (con el motor y la seguridad correctos) |
| `move timeout` | No se llego al final en *Move Timeout* | Aumente el tiempo si el techo es lento, o revise el motor/atasco |
| `driver fault: overcurrent` | Corriente por encima de `hb_overcurrent_raw` | Atasco mecanico o umbral demasiado bajo (seccion 3.8) |
| `driver fault: current sense saturated` | Lectura IS saturada (>= 4000) | Revise la red de IS (1 kOhm + diodo, seccion 3.5) |
| `STOP pressed` | PARO pulsado **o cable del PARO roto** | Revise el pulsador y el cable (NC a GND) |
| `ALARM: ...` | El supervisor agoto los reintentos (seccion 7.9) | Atienda el techo **fisicamente**: baliza parpadeando; la alarma se borra al cerrar el techo |

Si el estado es Error, cualquier orden explicita de abrir/cerrar (que no este bloqueada por PARO o ambos finales) reintenta y limpia un fallo de driver.

### 12.8 ASCOM no descubre el dispositivo

| Causa probable | Solucion |
| -------------- | -------- |
| Diferente subred | PC y ESP32 deben estar en la **misma red WiFi y subred** |
| Firewall de Windows | Permitir el puerto **UDP 32227** entrante y saliente |
| ASCOM Platform no instalado | Instalar desde https://ascom-standards.org |
| El ESP32 no esta conectado a WiFi | Verificar LED (fijo = conectado) o monitor serial |
| VPN activa | Desactivar VPN que podria bloquear trafico local |
| "Device is not connected" | Falta pulsar "Conectar" en el cliente (los dispositivos arrancan desconectados) |

### 12.9 MQTT no conecta

| Causa probable | Solucion |
| -------------- | -------- |
| Broker apagado o inaccesible | Verificar que el broker esta corriendo y es alcanzable desde la red |
| IP/puerto incorrecto | Verificar configuracion en pestana MQTT (el broker es obligatorio si MQTT esta activo) |
| Credenciales incorrectas | Verificar usuario y contrasena (la contrasena no se muestra; reescribala) |
| Firewall bloquea puerto 1883 | Abrir el puerto en el firewall del PC/servidor del broker |

El cliente MQTT intenta reconectar automaticamente con una espera creciente de 5 s a 60 s.

### 12.10 El sistema marca UNSAFE cuando deberia ser SAFE

| Causa probable | Solucion |
| -------------- | -------- |
| Acaba de arrancar | Hasta que hay datos validos el veredicto es UNSAFE / unknown (gracia de arranque de 90 s); la primera evaluacion con datos fija el estado sin esperar *Delay to Open* |
| Una metrica con **veto** esta insegura o sin dato | Por defecto el cielo tiene veto: nubes o fallo del MLX90614 fuerzan UNSAFE. Revise la pestana Status |
| Umbrales muy ajustados | Revisar los valores arm/disarm en la pestana Safety |
| Tendencias activas | Verificar que la velocidad de cambio no supera los umbrales de tendencia (humedad 5.0 %HR/min, cielo 1.0 C/min por defecto) |
| Datos obsoletos | Si el bucle de medida se retrasa o se para (lecturas mas viejas que el limite de la pestana Safety), la metrica no es valida; un veredicto de mas de 30 s tambien cuenta como inseguro |
| Un sensor esta FAILED | Los fallidos se excluyen de las metricas consultivas, pero si todos fallan (o falla uno con veto) el resultado es UNSAFE |
| Se esta usando el kit de puerta con la seta pulsada | La seta del kit no la ve el ESP32; compruebe el estado en la pestana Dome |

### 12.11 Lectura de temperatura del cielo incorrecta

La temperatura del cielo medida por el MLX90614 pasa por una **correccion algoritmica** que tiene en cuenta la temperatura ambiente. Factores que afectan la lectura:

- El sensor debe tener **linea directa de vision al cielo** sin obstaculos ni cristal
- Un **tubo o parasol** alrededor del sensor mejora las lecturas evitando radiacion lateral
- La **humedad alta** puede hacer que las lecturas del cielo sean mas calidas de lo esperado
- Verificar que el sensor no tiene **condensacion** en la lente

### 12.12 Error 401, 429 y avisos de la interfaz

| Sintoma | Causa | Solucion |
| ------- | ----- | -------- |
| HTTP 401 `api key required` al guardar | Hay clave de API configurada y no se envio o es incorrecta | Escribala en el campo **API key (this browser)** y pulse **Use** |
| HTTP 429 `too many failed attempts` | 5 intentos fallidos en 60 s: bloqueo de 30 s para todos los clientes | Espere el tiempo indicado (`Retry-After`) |
| Aviso amarillo "No API key is configured" | No hay clave de API | Configure una en la pestana Hardware (seccion 7.12) |
| Aviso amarillo "Invalid stored values were replaced by defaults at boot" (`config_sanitized`) | Al arrancar habia valores guardados invalidos y se usaron los de fabrica | Revise los campos listados y guarde |
| Aviso rojo "The stored configuration could not be read" (`config_recovered`) | `/config.json` danado; el original se conserva como `/config.bad.json` | Revise todo o importe un respaldo (seccion 11) |
| 400 `validation failed` con lista de campos | Un valor esta fuera de rango o dos funciones comparten un pin | Corrija los campos indicados; no se aplico nada |

### 12.13 Monitor serial para diagnostico

El monitor serial es la herramienta mas valiosa para diagnosticar problemas. Todos los mensajes de diagnostico comienzan con el caracter `#`.

**Configuracion:**

- Puerto: COM del ESP32
- Velocidad: **115200** baudios
- 8 bits, sin paridad, 1 bit de parada

**Mensajes importantes a buscar:**

| Mensaje | Significado |
| ------- | ----------- |
| `# AlpacaESP32 Safety Monitor v2.1.2` | Firmware arrancado correctamente |
| `# SettingsManager: Config loaded (schema v2)` | Configuracion cargada desde flash |
| `# SettingsManager: config.json migrated to schema v2` | Migracion desde la v2.0 (seccion 16) |
| `# SettingsManager: config.json unreadable -> kept as config.bad.json, using defaults` | Configuracion danada, arrancando con valores de fabrica |
| `# SettingsManager: invalid stored value replaced: ...` | Valor guardado invalido sustituido |
| `# DomeController: driver=...` | Driver del techo y estado inicial deducido de los finales de carrera |
| `# DomeController: state -> N [motivo]` | Cada cambio de estado del techo |
| `# DomeController: ALARM: ...` | Alarma del supervisor |
| `# WiFiManager: Connected to 'xxx'` | Conexion WiFi exitosa |
| `# WiFiManager: AP started, SSID: ... (WPA2/OPEN)` | Modo AP activo y si tiene contrasena |
| `# WiFiManager: Boot button long press` | Boton BOOT detectado |
| `# ApiAuth: too many failed attempts, authentication locked for 30 s` | Bloqueo 429 activado |
| `# BME280: init FAILED` / `# MLX90614: init FAILED` | Sensor no responde |
| `# SafetyEngine: ...` | Transiciones de la maquina de seguridad |

---

## 13. Referencia de la API REST

### 13.1 Endpoints de la interfaz web

Todos los endpoints aceptan y devuelven JSON (Content-Type: application/json), salvo donde se indique. **"Clave"** indica si la ruta exige la clave de API cuando esta configurada (cabecera `X-Api-Key` o parametro `apikey`); ver seccion 7.12. Las respuestas de error de validacion son HTTP 400 con `{"error":"validation failed","fields":[{"field":...,"message":...}]}`.

| Metodo | Ruta | Clave | Descripcion |
| ------ | ---- | ----- | ----------- |
| GET | `/` | No | Redirige a `/setup` |
| GET | `/setup` | No | Pagina web de configuracion |
| GET | `/generate_204`, `/hotspot-detect.html`, `/connecttest.txt`, `/ncsi.txt` | No | Sondeos de conectividad: en modo AP redirigen a `/setup` (portal cautivo); fuera del AP responden 404 |
| GET | `/api/sensors/health` | No | Salud y valores de los sensores |
| GET | `/api/safety/state` | No | Estado de la maquina de seguridad, metricas y tendencias |
| GET | `/api/hardware` | No | Configuracion de hardware (sin secretos; incluye `ntp_server`, `time_synced`, `api_key_set`, `ap_password_set`, `config_recovered`, `config_sanitized`) |
| POST | `/api/hardware` | **Si** | Guardar hardware (incluye `api_key` y `ap_password`, de solo escritura) |
| GET | `/api/safety` | No | Umbrales de seguridad |
| POST | `/api/safety` | **Si** | Guardar umbrales de seguridad |
| GET | `/api/dome` | No | Configuracion del techo y su estado en vivo (shutter, finales, driver, fallo, alarma, seguridad efectiva) |
| POST | `/api/dome` | **Si** | Guardar configuracion del techo; `confirm_driver_change` para cambiar `driver_type`; `safety_override` (solo RAM) |
| POST | `/api/dome/open`, `/api/dome/close`, `/api/dome/abort` | **Si** | Ordenes del techo (misma comprobacion previa y cola que Alpaca). Respuesta 200 `{"success":true,"result":"accepted"}` (o `"noop"`); 409 `{"success":false,"result":"blocked_by_safety \| hardware_not_configured \| busy \| not_supported \| faulted","error":"..."}` |
| POST | `/api/dome/clear_error` | **Si** | Borra el estado Error del techo (posicion deducida de los finales de carrera; nunca mueve el motor). Misma respuesta JSON |
| GET | `/api/mqtt` | No | Configuracion MQTT (la contrasena nunca se devuelve; `password_set`) |
| POST | `/api/mqtt` | **Si** | Guardar MQTT (`password` ausente = sin cambio, `""` = borrar) |
| GET | `/api/settings/export` | **Si** | Descargar la configuracion como JSON (sin secretos) |
| POST | `/api/settings/import` | **Si** | Importar configuracion desde JSON |
| GET | `/api/ota/version` | No | Version actual del firmware |
| POST | `/api/ota/upload` | **Si** | Subir y flashear firmware (multipart; cabecera opcional `X-Update-MD5`) |
| POST | `/api/ota/fs` | **Si** | Heredado/avanzado, no necesario para la interfaz: reemplaza la imagen SPIFFS (conserva `config.json` y `settings.json`) |
| GET | `/api/wifi/scan` | No | Escanear redes WiFi (asincrono) |
| GET | `/api/wifi/status` | No | Estado de la conexion WiFi |
| GET | `/api/wifi/networks` | No | Redes WiFi almacenadas (sin contrasenas) |
| POST | `/api/wifi/networks` | **Si** | Guardar la lista de redes |
| DELETE | `/api/wifi/networks` | **Si** | Eliminar una red almacenada (`{"ssid":"..."}`) |
| POST | `/api/wifi/connect` | **Si** | Conectar a una red WiFi y guardarla |
| POST | `/api/wifi/ap` | **Si** | Arrancar el AP de configuracion |

Respuestas de error generales: **401** `{"error":"api key required"}`; **429** bloqueo temporal; **409** OTA rechazada (techo en movimiento u otra actualizacion en curso).

### 13.2 Endpoints ASCOM Alpaca

Los miembros de los dispositivos Alpaca **no exigen clave de API** (excepto la accion `SetSafetyOverride`, la escritura de la configuracion `jsondata` y el guardado del servidor). `{n}` = 0 para los tres dispositivos.

| Protocolo | Ruta | Clave | Descripcion |
| --------- | ---- | ----- | ----------- |
| UDP 32227 | (broadcast) | No | Descubrimiento de dispositivos (responde con el puerto HTTP) |
| GET | `/management/apiversions` | No | Versiones de la API Alpaca soportadas |
| GET | `/management/v1/description` | No | Descripcion del servidor |
| GET | `/management/v1/configureddevices` | No | Lista de dispositivos (SafetyMonitor, Dome, ObservingConditions) |
| PUT/POST | `/management/v1/server/save` | **Si** | Guarda la configuracion de nombres/puertos del servidor Alpaca |
| GET | `/setup/v1/{tipo}/{n}/setup` | No | Pagina de configuracion del dispositivo (redirige a `/setup`) |
| GET | `/api/v1/safetymonitor/{n}/issafe` | No | Seguridad efectiva |
| GET | `/api/v1/dome/{n}/shutterstatus` | No | Estado del techo (0-4) |
| PUT | `/api/v1/dome/{n}/openshutter` | No | Abrir el techo (sujeto a `IsSafe`) |
| PUT | `/api/v1/dome/{n}/closeshutter` | No | Cerrar el techo |
| PUT | `/api/v1/dome/{n}/abortslew` | No | Parar (solo puente H) |
| PUT | `/api/v1/dome/{n}/action` | Solo `SetSafetyOverride` | Acciones `SetSafetyOverride` / `GetSafetyOverride` / `ClearError` |
| GET | `/api/v1/observingconditions/{n}/{propiedad}` | No | `temperature`, `humidity`, `pressure`, `dewpoint`, `skytemperature`, `cloudcover`, `skybrightness`, `skyquality` (estas dos solo con TSL2591), `averageperiod`, `sensordescription`, `timesincelastupdate` |
| GET/PUT | `/api/v1/{tipo}/{n}/connected`, `connect`, `disconnect`, `devicestate`, ... | No | Miembros comunes (seccion 8.3) |
| GET | `/api/v1/{tipo}/{n}/jsondata` | No | Configuracion del dispositivo (formulario de la pestana Devices) |
| POST | `/api/v1/{tipo}/{n}/jsondata` | **Si** | Cambiar la configuracion del dispositivo |
| GET | `/jsondata`, `/links` | No | Configuracion del servidor Alpaca y enlaces a los dispositivos |
| POST | `/jsondata` | **Si** | Cambiar la configuracion del servidor Alpaca |

Las rutas de `/api/` y `/management/` desconocidas devuelven HTTP 400 (convencion Alpaca); cualquier otra ruta desconocida, 404.

---

## 14. Especificaciones Tecnicas

### 14.1 Tabla de particiones de la flash

| Nombre | Tipo | Offset | Tamano | Uso |
| ------ | ---- | ------ | ------ | --- |
| nvs | data (nvs) | 0x9000 | 20 KB | Secretos, redes WiFi, identidad del Dome (wear-leveled) |
| otadata | data (ota) | 0xE000 | 8 KB | Selector de particion OTA |
| app0 | app (ota_0) | 0x10000 | 1.5 MB | Firmware principal |
| app1 | app (ota_1) | 0x190000 | 1.5 MB | Firmware de respaldo OTA |
| spiffs | data (spiffs) | 0x310000 | 320 KB | Configuracion JSON (`/config.json`, `/settings.json`); no contiene la interfaz web |

### 14.2 Almacenamiento de configuracion

| Tipo de dato | Ubicacion | Tecnologia | Supervive a... |
| ------------ | --------- | ---------- | -------------- |
| Redes WiFi (con contrasenas) | NVS | Preferences (wear-leveled) | Reinicios, OTA, flasheo del firmware |
| Clave de API (solo hash SHA-256), contrasena MQTT, contrasena del AP | NVS | Preferences | Reinicios, OTA, flasheo del firmware |
| Identidad del Dome (`unique_id`) y ultimo estado conocido | NVS | Preferences | Reinicios, OTA, flasheo del firmware |
| Configuracion de la aplicacion (hardware, seguridad, dome, MQTT) **sin secretos** | SPIFFS `/config.json` (esquema 2) | ArduinoJson; guardado atomico (archivo temporal + verificacion + renombrado) | Reinicios, OTA y flasheo normal de los 4 archivos. Solo se pierde con un borrado completo de la flash (`erase_flash`) |
| Nombres, descripciones y puertos Alpaca | SPIFFS `/settings.json` | ArduinoJson | Igual que `/config.json` |
| Interfaz web | Dentro de `firmware.bin` (flash de aplicacion, comprimida con gzip) | HTML/JS/CSS embebidos | Se actualiza con el firmware (OTA o cable) |

> **Nota**: Los secretos en NVS sobreviven incluso al re-flashear el firmware, ya que la particion NVS no se borra. Para borrarlos completamente (y la configuracion de SPIFFS), use la opcion ERASE del Flash Download Tool (`erase_flash` en esptool).

### 14.3 Sensores soportados

#### BME280

| Parametro | Rango | Precision | Resolucion |
| --------- | ----- | --------- | ---------- |
| Temperatura | -40 a +85 C | +/- 1.0 C | 0.01 C |
| Humedad | 0 a 100 % RH | +/- 3 % RH | 0.008 % |
| Presion | 300 a 1100 hPa | +/- 1.0 hPa | 0.18 Pa |

Fabricante: Bosch Sensortec. Interfaz: I2C. Alimentacion: 1.8V a 3.6V.

#### MLX90614

| Parametro | Rango | Precision | Resolucion |
| --------- | ----- | --------- | ---------- |
| Temp. objeto (IR) | -70 a +380 C | +/- 0.5 C | 0.02 C |
| Temp. ambiente | -40 a +125 C | +/- 0.5 C | 0.02 C |

Fabricante: Melexis. Interfaz: I2C (SMBus). Alimentacion: 3.0V a 3.6V (version de 3 V). Campo de vision: segun la variante del sensor.

#### TSL2591 (opcional)

Sensor de luz ambiente de alto rango dinamico (AMS). Interfaz: I2C, direccion 0x29, 3.3 V. El firmware lo maneja con registros directos, sin bloqueos y con **ganancia automatica** por pasos. Entrega SkyBrightness en lux y SkyQuality en mag/arcsec2. Una lectura saturada no da valor (no se sirven valores obsoletos); con luz cero, SkyBrightness es 0 y SkyQuality no tiene valor.

**Medidas derivadas:**

- **Punto de rocio**: formula de Magnus con la temperatura y la humedad del BME280 (sin valor fuera del rango de validez)
- **Cobertura nubosa**: **estimacion no calibrada** `100 + (skyTemp * 6.0)`, limitada entre 0% y 100%
- **SkyQuality**: estimacion no calibrada `-2.5 * log10(lux / 108000) + offset`
- **Ruido** (`noise_db`): metrica informativa del MLX90614, no interviene en la seguridad

### 14.4 Limites del sistema

| Parametro | Limite | Notas |
| --------- | ------ | ----- |
| Redes WiFi almacenadas | 3 maximo | Con prioridad configurable |
| Intervalo minimo de medicion | 3000 ms | Menos puede saturar el bus I2C |
| Longitud del hostname | 32 caracteres maximo | Letras, cifras, `-` y `_` |
| Clave de API | 32 caracteres maximo | Guardada como SHA-256 |
| Contrasena del AP | 8-63 caracteres, o vacia (AP abierto) | |
| Tamano maximo de firmware OTA | 1.5 MB | Limitado por la particion app |
| Sensores | hasta 8 registrados | BME280, MLX90614 y TSL2591 opcional |
| Dispositivos Alpaca | 3 (SafetyMonitor, Dome, ObservingConditions) | |
| Buffer MQTT | 1024 bytes | |
| Frecuencia WiFi | Solo 2.4 GHz | El ESP32 no soporta 5 GHz |

---

## 15. Glosario

| Termino | Definicion |
| ------- | ---------- |
| **ASCOM** | Astronomy Common Object Model. Estandar de comunicacion para equipos astronomicos |
| **Alpaca** | Version HTTP/REST multiplataforma del protocolo ASCOM |
| **AP** | Access Point (Punto de Acceso). Modo WiFi donde el ESP32 crea su propia red |
| **Baliza** | Luz o zumbador que avisa antes y durante los movimientos del techo y de las alarmas |
| **BME280** | Sensor digital de temperatura, humedad y presion atmosferica (Bosch) |
| **Broker** | Servidor central de MQTT que recibe y distribuye mensajes |
| **BTS7960 / IBT-2** | Driver de puente H de alta corriente para motores DC, en modulo IBT-2 |
| **Bus I2C** | Protocolo de comunicacion serial de 2 hilos (SDA + SCL) para conectar sensores |
| **ConformU** | Herramienta oficial de ASCOM para comprobar la conformidad de un dispositivo Alpaca |
| **Endstop** | Final de carrera: interruptor que indica que el techo ha llegado a su limite |
| **ESP32** | Microcontrolador de Espressif Systems con WiFi y Bluetooth integrados |
| **Fail-safe** | A prueba de fallos: ante un fallo o duda el sistema adopta el estado seguro (techo cerrado, inseguro) |
| **GPIO** | General Purpose Input/Output. Pines digitales del microcontrolador |
| **GND** | Ground (masa/tierra). Referencia de voltaje comun |
| **Histeresis** | Uso de dos umbrales distintos (arm/disarm) para evitar oscilaciones |
| **I2C** | Inter-Integrated Circuit. Protocolo de comunicacion (SDA=datos, SCL=reloj) |
| **IsSafe** | Propiedad Alpaca del SafetyMonitor: true si es seguro observar |
| **LWT** | Last Will and Testament. Mensaje MQTT que el broker publica si el dispositivo desaparece |
| **mDNS** | Multicast DNS. Permite acceder al dispositivo por nombre (ej: alpaca-esp32.local) en lugar de IP |
| **MLX90614** | Sensor infrarrojo de temperatura sin contacto (Melexis) |
| **MQTT** | Message Queuing Telemetry Transport. Protocolo de mensajeria para IoT |
| **NC / NO** | Normalmente cerrado / normalmente abierto (tipo de contacto de un interruptor o rele) |
| **NVS** | Non-Volatile Storage. Almacenamiento persistente del ESP32 con nivelacion de desgaste |
| **OTA** | Over-The-Air. Actualizacion de firmware por WiFi sin cable USB |
| **Override** | Anulacion de seguridad: permite abrir con condiciones inseguras; solo en RAM y caduca |
| **Punto de rocio** | Temperatura a la que el aire se satura de humedad y comienza a condensar |
| **SDA** | Serial Data. Linea de datos del bus I2C |
| **SCL** | Serial Clock. Linea de reloj del bus I2C |
| **SPIFFS** | SPI Flash File System. Sistema de archivos en la memoria flash del ESP32 |
| **SQM** | Sky Quality Meter. Medida de la oscuridad del cielo en mag/arcsec2 |
| **STA** | Station Mode. Modo WiFi donde el ESP32 se conecta a una red existente |
| **Supervisor** | Logica del techo que cierra automaticamente, reintenta y levanta alarmas |
| **Topic** | Canal de comunicacion en MQTT. Similar a un "tema" o "asunto" |
| **Veto** | Opcion de una metrica de seguridad: si esta insegura (o sin dato) fuerza UNSAFE por si sola |
| **VCC** | Voltage Common Collector. Pin de alimentacion positiva |
| **VIN** | Voltage Input. Pin de entrada de 5V en el ESP32 |

---

## 16. Migracion desde la v2.0

Si actualiza un dispositivo que ya funcionaba con la v2.0 (por OTA o por cable **sin borrar la flash**), en el **primer arranque** de la v2.1.0 ocurre automaticamente:

1. **La configuracion se migra al esquema 2**. Se conservan los ajustes de hardware, seguridad y MQTT de `/config.json`; el archivo se reescribe con `schema_version: 2`. Si habia ajustes del Dome en la NVS de una version intermedia, tambien se migran. El monitor serial muestra `config.json migrated to schema v2`.
2. **Los secretos pasan a la NVS**. La **clave de API** que hubiera en el archivo se convierte en un hash SHA-256 y la **contrasena MQTT** se mueve a la NVS; dejan de estar en `/config.json`, y ya no se devuelven ni se exportan.
3. **El AP de configuracion se mantiene abierto** (sin contrasena) en dispositivos que ya existian, para que nadie quede fuera de su equipo por la actualizacion. Puede ponerle contrasena en la pestana Hardware (seccion 6.5).
4. **El driver de rele de la v2.0 ya no existe**. La v2.0 manejaba el techo con pines de rele (`motor_open_pin`, `motor_close_pin`, `motor_power_pin`); esos ajustes **se ignoran**. Tras la migracion el techo queda con `driver_type = 0` (**sin configurar**, estado Error "unconfigured"): **debe elegir el nuevo driver** (puente H o kit de puerta) en la pestana Dome, confirmar el cambio y reiniciar, y cablear segun la seccion 3.
5. **El valor de fabrica de `endstop_active_low` cambio a `false`** (antes `true`). Si su configuracion no lo tenia guardado, el nuevo valor es `false` = nivel ALTO = limite alcanzado (microinterruptor NC a GND con pull-up, seccion 3.10). Si lo tenia guardado, **se conserva su valor anterior**. **Revise la polaridad** en la pestana Dome comprobando el estado de cada final de carrera accionandolo a mano (checklist 3.14, paso 6): con una polaridad equivocada ambos finales aparecen activos.
6. **El techo ya no arranca "cerrado"**: la posicion inicial se deduce de los finales de carrera (seccion 7.11).
7. **Cambios de comportamiento a tener en cuenta**: la seguridad efectiva del techo exige un veredicto reciente; los sensores obsoletos o fallidos cuentan como inseguros; la temperatura del cielo tiene **veto** por defecto; la apertura automatica por cambio de estado ya no existe (el techo solo cierra solo; abrir es siempre una orden); se anaden la clave de API, el bloqueo 429 y los nuevos campos de seguridad con sus valores de fabrica.

> **Importante**: tras migrar, **exporte un respaldo** (seccion 11), **configure una clave de API**, **elija y pruebe el driver con el motor desconectado** y repase el checklist de la seccion 3.14.

Si en cambio borra la flash por completo (ERASE / `erase_flash`), la configuracion de la aplicacion (SPIFFS) se pierde y el dispositivo arranca con valores de fabrica; tambien se pierde lo que hay en NVS (redes WiFi, clave de API, contrasena del AP, identidad del Dome). Un flasheo normal de los 4 archivos no borra ni SPIFFS ni NVS.

---

## 17. Historial de Versiones

| Version | Fecha | Cambios principales |
| ------- | ----- | ------------------- |
| v2.1.2 | 2026-12-03 | ObservingConditions declara solo los sensores detectados y `timesincelastupdate` devuelve -1 sin lectura; ConformU sin incidencias en los tres dispositivos (placa sin sensores) |
| v2.1.1 | 2026-12-03 | Interfaz web incluida en el firmware (ya no existe `spiffs.bin`; una sola actualizacion OTA de `firmware.bin` actualiza tambien la interfaz) y disponible en ingles y espanol; corregidas la pestana Devices (formularios de los tres dispositivos), la perdida del formulario al guardar y la carga incompleta de paginas; correcciones de conformidad ASCOM (IsSafe desconectado, parametros PUT sensibles a mayusculas, Dome sin driver); servidor web actualizado por avisos de seguridad; nuevo `GET /api/system` |
| v2.1.0 | 2026-12-02 | Techo con dos drivers (puente H BTS7960/IBT-2 y kit de puerta de nivel), finales de carrera NC, pulsadores ABRIR/CERRAR/PARO y baliza; tarea y supervisor del techo con cierre automatico por nivel, reintentos, alarma y gracia de arranque; seguridad con **veto**, datos obsoletos = inseguro, tendencia de temperatura del cielo y limites de antiguedad configurables; dispositivo Alpaca **Dome** y conformidad ASCOM (SafetyMonitor 3, Dome 3, ObservingConditions 2); sensor opcional TSL2591 (SQM) con registro de sensores; almacenamiento v2 (`/config.json`, secretos en NVS), validacion central de la configuracion y migracion automatica desde la v2.0; clave de API con hash y bloqueo 429; OTA de firmware y sistema de archivos con MD5 y rechazo si el techo se mueve; WiFi no bloqueante con AP WPA2 y portal cautivo; MQTT con retencion, ultima voluntad (`status`) y `dome/state`; documentacion de hardware con esquemas |
| v2.0.0 | 2026-05-03 | Version inicial documentada. Reescritura completa del firmware con interfaz web de 9 pestanas, logica de seguridad con histeresis y tendencias, soporte MQTT, OTA, backup/restore, portal cautivo WiFi, control de rele configurable |

---

*Este manual corresponde al firmware AlpacaESP32 Safety Monitor v2.1.2*
*Proyecto basado en ASCOM Alpaca para ESP32*

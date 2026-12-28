# Cambios del programa del volante

Cada versión: la sección `## X.Y.Z` (sin otro texto en esa línea). Celta
Hub muestra estas notas al ofrecer la actualización.

## 1.7.1

- Instalación básica (alarma sin los cables de contacto y puerta): el módulo
  entra en bajo consumo mientras la alarma está armada y despierta al desarmar.
  Con la alarma desarmada, las teclas del volante siguen siempre activas.
- Si actualiza desde la 1.5.1 o anterior: desconectar antes lo que haya en los
  GPIO 25, 26, 27 y 14. Los 4 botones de prueba ya no existen.

## 1.7.0

- Alarma KUBE: luces de posición al desarmar (30 s o hasta dar contacto) y al
  armar (5 s), y estado de la alarma y de los seguros. Viene apagada: se activa
  en Auto Hub › Vehículo › Alarma, solo con el circuito instalado.
- Sin los cables de contacto y puerta, el módulo no entra en bajo consumo: las
  teclas del volante siguen siempre activas.
- Incluye la 1.6.0: señales del auto, luminosidad del panel y de las teclas, y
  encendido automático de la pantalla.
- Los 4 botones de prueba (GPIO 25, 26, 27 y 14) dejan de existir. Desconectar
  lo que haya en esos pines antes de actualizar.

## 1.5.1

- Corrige que todas las teclas del comando derecho salían como «mantener»:
  el ESP32 no detectaba que se soltaban (su entrada analógica no llega a
  3,3 V).
- Ignora las lecturas del primer instante al encender.
- Diagnóstico en el Monitor serie: muestra lo que lee cada comando (mV,
  kΩ y qué tecla es), para ajustar los valores.

## 1.5.0

- Lee los comandos del volante Chevrolet: izquierdo (crucero, RES+, SET−,
  cancelar) en GPIO 34 y derecho (volumen + y −, SRC arriba, abajo y
  apretado, teléfono y silencio) en GPIO 35. 11 teclas en total.
- Volumen + y − repiten mientras se mantienen apretados.
- Las teclas apretadas a medias se ignoran (no disparan otra tecla).
- Avisa si se desconecta el comando izquierdo.
- Los 4 botones de prueba (GPIO 25, 26, 27 y 14) siguen funcionando.

## 1.4.0

- Nombre nuevo en Bluetooth: «Auto Hub Volante» (antes «Celta Volante»).
  Sigue conectándose solo, no hace falta volver a vincularlo.

## 1.3.1

- Versión de prueba de la actualización por Bluetooth (solo agrega un
  mensaje en el Monitor serie al arrancar).

## 1.3.0

- Actualización por Bluetooth desde Celta Hub (sin cable).
- Parpadeo rápido del LED mientras se actualiza.

## 1.2.0

- Informa su versión a Celta Hub.

## 1.1.0

- Toque y mantener (0,6 s) en cada botón.

## 1.0.0

- 4 botones digitales por Bluetooth.

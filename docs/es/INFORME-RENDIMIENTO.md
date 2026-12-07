# Informe de rendimiento: Forza Horizon 6 en Radeon Vega 8 con el parche Fz6 Vega

Capítulo de rendimiento del informe técnico. Datos del 6-dic-2026, Forza Horizon 6 3.498.592.0.

**Equipo:**
- Ryzen 7 5800U con Radeon Vega 8 y 512 MB de memoria de video reservada.
- 24 GB DDR4-3200 asimétricos (8 + 16).
- Windows 11 Pro 26300, controlador AMD 31.0.21927.6001.

## Método

- **Monitoreo pasivo:** `tools/monitor-pasivo.ps1`, cada 5 s y con prioridad baja (≈0,2 % de CPU). Usa contadores de Windows, zonas térmicas ACPI, eventos de Windows y el registro del traductor. No toca el juego.
- **Recorte:** se descartan los primeros 150 s (inicio y carga del mundo).
- **Comparación:** `tools/comparar-sesiones.ps1` usa bloques de 1 minuto y z = diferencia / error estándar combinado; |z| < 2 está dentro de la variabilidad.
- **Costo del registro:** `tools/costo-registro.ps1` reproduce `log()` del traductor fuera del juego.
- **FPS:** los observó el usuario en Xbox Game Bar. No hay registro de tiempos por cuadro.

## Resultados (en juego)

| | 7n (registro detallado) | 7o (registro normal) |
|---|---|---|
| Duración | 10,5 min | 21,7 min |
| GPU, motor 3D | 96 % | 95 % |
| CPU del juego / hilo más cargado | 19 % / 49 % | 19 % / 49 % |
| RAM del juego / memoria compartida de GPU | 8,7 GB / 4,3 GB | 8,6 GB / 4,2 GB |
| Rechazos del traductor, TDR, cierres | 0 / 0 / 0 | 0 / 0 / 0 |
| Registro del traductor | 55 913 líneas, 7,3 MB | 120 líneas, 8,4 KB |

- **Cuello de botella:** la GPU, saturada con las dos revisiones.
- **No limitan:** la CPU (a ~1,5 GHz porque cede potencia a la GPU), la memoria (~6 GB libres) ni la temperatura (sin limitación pasiva).
- **Posible límite secundario, no medido:** la RAM asimétrica deja 8 GB en canal simple.
- **Costo del registro detallado:** 6,2 µs por línea, unos 0,35 s de CPU cada 10 min. Con dos hilos escribiendo a la vez, la espera por el lock llega a ~10 ms.

**Comparación 7n contra 7o:**
- CPU y GPU tienen |z| < 1: sin diferencia medible.
- La única mejora segura son las escrituras a disco (−99,9 %).
- Los tirones no se pudieron cuantificar: el muestreo de 5 s no los ve.
- Las diferencias de temperatura y RAM libre se explican por las condiciones (batería llena, duración, estado del sistema), no por la revisión.

**Evaluación del usuario:** jugó las dos revisiones y no percibió una diferencia significativa de
fluidez.

**Conclusión:** el registro detallado no limita el rendimiento en esta configuración. La 7n, que
carga con Smart App Control activo, rinde igual que la 7o en todo lo medible.
- **Revisión recomendada:** la 7n.
- **7o:** se conserva como variante con registro optimizado, sin mejoras de rendimiento concluyentes.

## Limitaciones de la medición

- **FPS y tiempos por cuadro:** no se midieron directamente. Solo hubo observación en Xbox Game Bar, sin registro, y no se usó ninguna herramienta de captura de cuadros.
- **Muestras:** una sola partida por revisión, con duración, estado de la batería y recorrido distintos.
- Para medir tirones de streaming con precisión harían falta varias partidas alternadas (`package/COMPARACION-7n-7o.md`) con un registro de tiempos por cuadro.

## Evidencia

- `evidence/sesion-juego-20261206/` (7n) y `evidence/sesion-juego-20261206-7o/` (7o): muestras, resúmenes, registros del traductor, eventos y `ANALISIS.md`.
- `evidence/comparacion-7n-7o-20261206.txt`.
- `docs/es/INVESTIGACION-SAC.md`.

## Actualización: mediciones con el benchmark integrado y PresentMon

Las limitaciones anteriores sobre FPS y tiempos por cuadro se cubrieron en una segunda etapa. Esa etapa usó el
benchmark integrado del juego, sensores ADL a 250 ms y PresentMon 2.6.1.

Resultados, configuración recomendada, método y limitaciones: [`GUIA-CONFIGURACION-VEGA8.md`](GUIA-CONFIGURACION-VEGA8.md).

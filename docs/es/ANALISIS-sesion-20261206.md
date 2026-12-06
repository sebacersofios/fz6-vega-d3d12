# Sesión de juego del 6-dic-2026 con la revisión 7n: análisis

Equipo: Ryzen 7 5800U con Radeon Vega 8 (`equipo.txt`). Forza Horizon 6 3.498.592.0, parche 7n
(`3083704A…A227`), Smart App Control, Defender y firewall activos. Notebook enchufada; la batería
se cargó del 76 % al 84 % durante la partida. Monitoreo pasivo cada 5 s con
`tools/monitor-pasivo.ps1` (prioridad baja; usó 0,2 % de CPU en promedio).

- Juego abierto de 13:55:34 a 14:06:01 (10 min 27 s); 94 muestras.
- Las cifras "en juego" descartan los primeros 150 s (pantallas de inicio y carga del mundo):
  71 muestras (`resumen-en-juego.txt`). La serie completa está en `resumen.txt` y `muestras.csv`.
- **FPS:** el usuario los leyó en Xbox Game Bar; no los registró este monitor.

## Resultados

| Métrica (en juego) | Promedio | p95 | Máximo |
|---|---|---|---|
| GPU, motor 3D (juego) | **96,4 %** | 100 % | 100 % |
| GPU, motor de copia | 1,2 % | 8 % | 10 % |
| GPU, cómputo | 0 % | 0 % | 0 % |
| CPU del juego (% de 16 hilos) | 18,9 % | 26,2 % | 32,8 % |
| Hilo lógico más cargado | 49 % | 72 % | 96 % |
| Frecuencia efectiva de la CPU | 1530 MHz | 1825 MHz | 2775 MHz |
| RAM del juego (working set) | 8,7 GB | 9,0 GB | 9,1 GB |
| Memoria de video dedicada (juego) | 402 MB | 427 MB | 430 MB (de 512 MB) |
| Memoria compartida de GPU (juego) | **4,3 GB** | 4,5 GB | 4,6 GB |
| RAM libre del sistema | 5,9 GB | — | mín. 5,6 GB |
| Memoria comprometida | 20,7 GB de 31,5 GB | — | 21,0 GB |
| Temperatura zona CPU (ACPI `CPUZ`) | 57 °C | 68 °C | 68 °C (84 °C durante la carga) |
| Límite térmico pasivo, todas las zonas | 100 % (sin limitación) | | |

Notas sobre la medición:
- La zona ACPI `GFXZ` marca 25,1 °C fijos durante toda la sesión: no parece un sensor real de la GPU.
- Windows no expone la temperatura propia de la Vega.

**Estabilidad:**
- El juego respondió en todas las muestras.
- **0 barreras rechazadas** y 0 avisos en el registro del proxy.
- Ningún evento de Windows: sin cierres inesperados (Application 1000/1001/1002), sin reinicios del controlador (TDR, System 4101) y sin eventos 41/6008 ni del controlador AMD (`eventos-windows.txt`).
- Cierre normal por el usuario.

**Registro del proxy (7n, detallado fijo):** `proxy-24376.log`.
- 55 913 líneas y 7,3 MB en 10,5 min, unos 42 MB por hora.
- El 91 % son trazas `CreatePlacedResource2 native` (50 652). Vienen sobre todo de dos hilos de streaming, con 11 982 y 11 363 líneas.
- Ritmo: unas 6000 líneas por minuto en el mundo. Hubo 16 segundos con más de 500 líneas; el pico fue de 1511 líneas en un segundo, durante la carga.

## Costo del registro detallado

`tools/costo-registro.ps1` reproduce la secuencia de `log()`: escribir la línea y hacer
`fflush` bajo un lock, con el CRT universal y en `%TEMP%`. El resultado está en `costo-registro.txt`.

- **6,2 µs por línea** con un hilo y 6,3–6,5 µs con 2 o 4 hilos.
- Con dos hilos escribiendo a la vez, la peor espera por el lock llega a **~10 ms** (un turno del planificador). Con un solo hilo no pasa de 0,5 ms.

Estimación para la sesión:
- 55 913 × 6,2 µs ≈ **0,35 s de CPU en 10,5 min**, es decir ≈ 0,06 % del tiempo de un hilo.
- En el peor segundo: 1511 × 6,2 µs ≈ 9,4 ms.
- El hilo de render casi no escribe: las líneas de `Barrier`/`ExecuteCommandLists` son unas 300 en toda la sesión.
- Riesgo residual: esperas de hasta ~10 ms en los hilos de streaming cuando dos de ellos registran a la vez. Eso podría alargar la llegada de texturas, pero no frena el cuadro directamente.

La 7n también ejecuta en cada `Barrier` el inventario de patrones (`log_patterns`), que la 7o
desactiva en modo normal. Ese costo es de CPU, por llamada y en el hilo de render, y no se midió.
Mientras la GPU esté al 96–100 %, tampoco debería limitar los FPS.

## Cuellos de botella

1. **GPU (principal y comprobado).** El motor 3D de la Vega 8 estuvo al 96 % de promedio y al 100 %
   en la mediana. Todo el uso de GPU del sistema era del juego. Lo que reduzca trabajo de GPU
   (resolución interna, calidad) es lo único que puede subir los FPS de forma apreciable.
2. **Ancho de banda de memoria (probable, no medido).** La Vega usa la RAM del sistema: el juego
   tenía 4,3 GB en memoria compartida.
   - La RAM es **asimétrica**: 8 GB (Samsung) + 16 GB (Micron) DDR4-3200.
   - En modo "flex", solo los primeros 16 GB (8+8) funcionan en doble canal; los 8 GB restantes van en canal simple.
   - Windows no expone contadores de ancho de banda, así que no se puede confirmar qué parte de la memoria de la GPU cayó en la zona de canal simple.
3. **No limitan:**
   - **CPU:** el juego usa ~19 % del total y el hilo más cargado ronda el 49 %.
   - **RAM:** quedaron ~6 GB libres y solo hubo lectura de páginas durante la carga.
   - **Temperatura:** ninguna zona activó el límite pasivo. La CPU estuvo a 55–68 °C en juego.
   - **Traductor:** sin rechazos ni reinicios.

**La CPU bajó a ~1,5 GHz efectivos en juego**, contra 3,8 GHz durante la carga. No hay
limitación térmica, y el plan de energía con CA ya está en "Mejor rendimiento". Es coherente con
el presupuesto de potencia compartido del APU: con la GPU al 100 %, el firmware le da la potencia
a la GPU. Con la CPU lejos de saturar, no es un límite.

## Optimizaciones a evaluar (por impacto esperado)

| # | Optimización | Impacto esperado | Riesgo / costo | Estado |
|---|---|---|---|---|
| 1 | Bajar la resolución interna: escala de resolución o FidelityFX (el juego trae `amd_fidelityfx_upscaler_dx12.dll`) | Alto (cuello en GPU) | El escalador puede usar patrones de barreras nuevos: revisar rechazos con `Comprobar.cmd` después de probarlo | A probar por el usuario |
| 2 | Bajar opciones caras de GPU (sombras, reflejos, oclusión ambiental, densidad de vegetación) una por una | Medio-alto | Ninguno | A probar por el usuario |
| 3 | RAM en par simétrico (2×16 GB DDR4-3200), para tener todo en doble canal | Medio, no cuantificado | Costo de hardware | Opcional |
| 4 | Mismas condiciones de energía: enchufada y con la batería ya cargada (cargar durante el juego consume parte de la potencia disponible) | Bajo-medio | Ninguno | Recomendado para mediciones |
| 5 | Registro reducido (7o) | Bajo según la estimación (≈0,06 % de CPU; posibles esperas de 10 ms en streaming) | Smart App Control la bloquea | Medir con `COMPARACION-7n-7o.md` |
| 6 | Limpiar los registros (`Comprobar.cmd -LimpiarRegistros`) | Solo disco (~42 MB por hora de juego) | Ninguno | Recomendado |

No se cambió ningún ajuste del juego ni de Windows.

## Archivos de evidencia

| Archivo | Contenido |
|---|---|
| `muestras.csv` | Muestras cada 5 s |
| `resumen.txt`, `resumen-en-juego.txt` | Estadísticas completas y sin la carga |
| `proxy-24376.log` | Registro completo del traductor |
| `eventos-traductor.txt`, `eventos-windows.txt` | Estabilidad |
| `costo-registro.txt` | Microbanco del registro |
| `codeintegrity-hoy.txt` | Bloqueos de Smart App Control del día |
| `equipo.txt` | Hardware, controlador y configuración |
| `fin.txt` | Resumen del monitor |

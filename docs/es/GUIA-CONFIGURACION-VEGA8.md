# Guía de configuración gráfica para Radeon Vega 8

Configuración recomendada de Forza Horizon 6 sobre el traductor `fz6-vega-d3d12` (revisión 7n), con los
resultados experimentales en los que se basa, el método de medición y sus limitaciones.

> **Alcance:** todo lo que sigue se midió en **un solo equipo**: un portátil con Ryzen 7 5800U, Radeon Vega 8,
> 24 GB de RAM, pantalla de 1366×768, Windows 11 y el controlador AMD 31.0.21927.6001, conectado al cargador.
> En otro equipo las cifras pueden ser distintas. Las cifras son el "FPS de GPU" del benchmark integrado del
> juego (ver [Método](#método)), no FPS garantizados en partidas reales.

## Resumen

- **Recomendada: "P2 + CAS Calidad"**, con **~28 FPS de GPU** (1 % bajo: 20,5) en el benchmark integrado. Es
  **+47 %** sobre la configuración de partida (19,1 FPS en la misma sesión). La latencia baja de ~163 a ~112 ms.
- **Más nítida: "P2 + CAS Calidad Ultra"**, con ~25 FPS.
- **No conviene:** FSR 3.1.5 (ni como escalador ni como AA), bajar la resolución de pantalla a un modo no
  nativo, desactivar el boost de la CPU o limitar su frecuencia.
- El límite es la GPU con un presupuesto sostenido de ~14 W para todo el APU. Ningún ajuste del juego cambia
  eso. 30 FPS estables no se alcanzaron sin degradar mucho la imagen.

## Configuración recomendada

Partí del preajuste **Baja** y cambiá estos valores. El juego pasa el preajuste a "Personalizado". Lo que no
aparece en la tabla queda como en Baja (texturas, iluminación global, terreno, etc.).

### Video

| Opción | Valor | Motivo |
|---|---|---|
| Resolución | **Nativa del panel** (aquí 1366×768) | Los modos no nativos rindieron igual o peor pese a tener menos píxeles |
| Sincronización vertical (VSync) | Desactivada | Con ~25 FPS, VSync a 60 Hz duplica cuadros y agrega espera |
| Límite de FPS | Sin límite | |
| Antialiasing | **TAA** | FSR AA nativo cuesta ~22 ms por cuadro más |
| FSR 3.1.5 / XeSS | Desactivados | Ver [FSR](#por-qué-no-fsr-3) |
| Escalado de resolución (CAS) | **Calidad** (alternativa: Calidad Ultra) | El escalador más barato del menú |
| Desenfoque de movimiento | Corto | Sin impacto medible; a gusto |

### Gráficos

| Opción | Valor | Efecto medido |
|---|---|---|
| Sombras | **Baja (se conservan)** | Quitarlas cambia mucho la imagen; se priorizó conservarlas |
| Sombreado | Baja | P1: +5 % junto con las tres siguientes |
| Partículas | Muy bajo | |
| Niebla volumétrica | Desactivada | |
| Efectos de lente | Desactivados | |
| Geometría | **Muy bajo** | P2: +10 % más sobre P1, junto con las dos siguientes |
| Reflejos del auto | Muy bajo | |
| Reflejos en espacio de pantalla (SSR) | Desactivados | |

**Costo visual:** reflejos y geometría lejana más simples, sin niebla volumétrica y algo menos de nitidez
por el escalado CAS. Las sombras, las texturas y la resolución de salida se mantienen.

El preajuste **Muy bajo** del juego rinde parecido (22,6–25,2 FPS sin CAS) pero quita las sombras por completo.
P2 conserva las sombras con un rendimiento similar.

## Resultados

Benchmark integrado de 60 s, revisión 7n, Smart App Control activo, con cargador. **FPS = "FPS de GPU"** que
informa el juego (promedio / 1 % bajo). Datos completos: [`evidence/rendimiento-etapa2-20261206/`](../../evidence/rendimiento-etapa2-20261206/).

"C3" es la configuración de partida: 1366×768 nativa, preajuste Baja, TAA, VSync desactivada.

### Sesión 3 (la comparación válida para la recomendación)

| Configuración | FPS | 1 % bajo | Latencia | vs C3 |
|---|---|---|---|---|
| C3 | 19,2 | 14,9 | 163 ms | — |
| C3 tras un ciclo de resolución | 19,0 | 14,8 | 165 ms | −1 % |
| P1 = C3 + sombreado Baja, partículas Muy bajo, sin niebla, sin efectos de lente | 20,0 | 15,4 | 156 ms | +5 % |
| P2 = P1 + geometría Muy bajo, reflejos del auto Muy bajo, sin SSR | 22,1 | 17,2 | 141 ms | +16 % |
| **P2 + CAS Calidad** | **28,0** | **20,5** | **112 ms** | **+47 %** |
| P2 + CAS Calidad Ultra | 25,5 | 16,4 | 123 ms | +34 % \* |

\* El juego marcó esa corrida como "Prueba incorrecta" porque perdió el foco del teclado durante la carrera.
La cifra es orientativa.

### Sesión 1: escalado, CPU y FSR

| Configuración | FPS | 1 % bajo | Nota |
|---|---|---|---|
| C3 (dos corridas) | 20,5 / 20,5 | 16,6 / 16,5 | repetibilidad dentro de la sesión: ±0,2 FPS |
| C3 sin boost de CPU (estado máximo 99 %) | 20,5 | 16,3 | sin efecto |
| C3 con CPU limitada a 1200 MHz | 19,7 | 15,9 | peor; la GPU no recibe más potencia |
| C3 + CAS Calidad Ultra / Calidad / Balanceado / Rendimiento | 22,6 / 23,8 / 24,9 / 26,0 | 18,3 / 19,0 / 19,8 / 19,9 | sobre la base C3, sin bajar ajustes |
| 1280×720 (modo de pantalla no nativo) | 17,8 / 17,9 | 14,1 / 14,5 | sesión ya "lenta" (ver limitaciones) |
| 1024×768 (4:3, barras laterales) | 20,5 | 16,2 | idem; campo de visión menor |
| FSR 3.1.5 Calidad (912×512 interno) | 18,3 | 15,1 | idem |
| FSR 3.1.5 AA nativo | 14,1 | 12,0 | idem |
| Sin antialiasing | 18,0 | 15,0 | idem |
| C3, control al final de la sesión | 17,6 | 15,1 | 14 % menos que al inicio con la misma configuración |

### Sesión 2: preajuste Muy bajo (con PresentMon)

| Configuración | FPS (juego) | FPS (PresentMon) | Tiempo por cuadro p50 / p99 / p99,9 |
|---|---|---|---|
| C3 tras reabrir el juego | 18,9 | 18,3 | 54,1 / 74,9 / 108,2 ms |
| Muy bajo | 22,6 | 21,7 | 45,3 / 60,0 / 65,7 ms |
| Muy bajo tras un ciclo de resolución (dos corridas) | 25,2 / 25,2 | 24,2 / 24,2 | 40,9 / 51,3 / 56,1 ms |
| Muy bajo tras un segundo ciclo | 24,7 | 23,8 | 41,6 / 51,6 / 59,5 ms |

PresentMon informó el modo de presentación **Hardware: Independent Flip** en todas las corridas: no hay
composición del escritorio en medio.

### Sensores durante las corridas

En todas las configuraciones, los sensores ADL dieron valores casi idénticos:

- APU: ~14 W sostenidos, de los que la GPU usa ~10 W.
- GPU: 1250–1300 MHz con actividad del 97–100 %.
- CPU: ~1,5 GHz.
- Memoria: 800 MHz.
- Temperatura: 58–60 °C, sin estrangulamiento térmico.

El juego informó el 99,7–100 % de los cuadros limitados por la GPU.

## Interpretación

### El costo fijo por cuadro domina

Con C3, el barrido de CAS se ajusta a unos **35 ms fijos + ~13 ms por megapíxel**. Las escalas internas de CAS
son supuestas (1,3 / 1,5 / 1,7 / 2,0), porque el juego no las informa.

- Por eso bajar solo la resolución no alcanza 30 FPS: aun con 0 píxeles quedarían ~35 ms (~28 FPS).
- Bajar geometría, reflejos y SSR reduce la parte fija. Después de eso, CAS rinde más: +27 % sobre P2, frente
  a +16 % sobre C3.

### Por qué no FSR 3

- FSR AA nativo cuesta ~22 ms por cuadro más que TAA.
- FSR Calidad rindió ~12 ms por cuadro peor que CAS con una escala interna equivalente.
- El traductor no lo explica. Cada punto de sincronización que agrega cuesta ≤25 µs, y FSR suma del orden de
  decenas, es decir, menos de 1 ms.
- Se atribuye al costo propio de los pases de cómputo de FSR 3 en una iGPU de ~0,7 TFLOPS con ancho de banda
  compartido. **No se confirmó con un desglose por pase**, y ambas cifras de FSR se midieron en la parte
  "lenta" de la sesión 1, así que la comparación es aproximada.

### Por qué no ayudan la CPU ni la energía

- El juego está limitado por la GPU en casi el 100 % de los cuadros.
- Quitar el boost o limitar la CPU no entrega más vatios a la GPU: el límite sostenido de ~14 W no se pudo
  redistribuir con mecanismos oficiales de Windows o AMD.
- **No se usaron** herramientas que cambian límites eléctricos o térmicos a bajo nivel (RyzenAdj, controladores
  de kernel de terceros). Se descartaron por seguridad y no se recomiendan.

### Resolución dinámica

El menú no ofrece resolución dinámica. Existe una opción oculta en el archivo de configuración que no está
documentada; **no se probó**.

## Método

1. **Benchmark integrado del juego**, carrera de 60 s. Las cifras se transcribieron de la pantalla de
   resultados: FPS de GPU, 1 % y 0,1 % bajos, CPU de simulación y de render, intermitencias, porcentaje
   limitado por la GPU, latencia y resolución de render.
   - "FPS de GPU" es el costo de renderizado sin la espera de VSync. Con VSync desactivada coincide con el
     FPS logrado, ±1.
   - La primera corrida tras abrir el juego se descarta como precalentamiento.
2. **Sensores del controlador AMD (ADL)** cada 250 ms, solo lectura: reloj, actividad, potencia y temperatura
   de GPU y CPU, reloj de memoria y estado de estrangulamiento. Se recortan por corrida con `marcas.csv`
   (etiqueta, inicio, fin).
3. **PresentMon 2.6.1** en modo continuo (sesión 2): tiempos por cuadro reales, GPUBusy y modo de
   presentación. Se abre como administrador **antes** del juego, para que el aviso de UAC no quede detrás de la
   pantalla completa.
4. **Uso de la GPU por proceso** (sesión 3), con los contadores "GPU Engine" de Windows, sin permisos de
   administrador. Sirve para ver qué otras aplicaciones comparten la iGPU.
5. **Diseño:** las configuraciones se comparan **solo dentro de una misma sesión del juego**, con un control
   A-B-A al final. Las configuraciones del juego se respaldan cada vez que cambian.
6. **Condiciones fijas:**
   - Cargador conectado.
   - El mismo modo de energía de Windows en todas las corridas ("Mejor rendimiento") y el estado máximo del procesador al 100 %.
   - Revisión 7n.
   - Smart App Control, Defender, firewall y antitrampas activos.
   - El juego en primer plano durante cada corrida.

### Herramientas (en `tools/`)

| Archivo | Qué hace |
|---|---|
| `AdlSensores.cs` | Lectura pasiva de sensores por ADL (`atiadlxx.dll` del controlador). No usa ninguna función `*_Set` |
| `registrar-sensores.ps1` | Sensores cada 250 ms en `sensores.csv` y respaldo de la configuración del juego cuando cambia |
| `registrar-actividad.ps1` | Uso de la GPU y de la CPU por proceso cada ~2 s en `actividad.csv` |
| `resumir-benchmark.ps1` | Cruza `resultados-benchmark.csv`, `marcas.csv` y `sensores.csv`; agrupa por configuración |
| `sesion-medicion.ps1` | Sesión completa: verificaciones, sensores, respaldos y PresentMon (`-Continuo`) |
| `resumir-presentmon.ps1` | Resumen de grabaciones de PresentMon por tecla rápida |
| `analizar-presentmon-continuo.ps1` | Recorta una grabación continua de PresentMon por `marcas.csv` y calcula percentiles |

Ninguna herramienta modifica el juego, el traductor, el controlador ni la configuración del sistema.
`sesion-medicion.ps1` solo lee la configuración de energía. PresentMon **no se incluye**: descargalo de
[GameTechDev/PresentMon](https://github.com/GameTechDev/PresentMon/releases) (licencia MIT) e indicá su ruta con
`-PresentMon`.

Ejemplo:

```powershell
# Ventana 1: sensores (sin administrador)
.\tools\registrar-sensores.ps1 -Carpeta .\medicion
# ...correr el benchmark, anotar cada corrida en medicion\marcas.csv y medicion\resultados-benchmark.csv...
New-Item .\medicion\detener.txt          # detiene el registro
.\tools\resumir-benchmark.ps1 -Carpeta .\medicion
```

El formato de `resultados-benchmark.csv` y `marcas.csv` es el de los archivos en `evidence/rendimiento-etapa2-20261206/`.

## Limitaciones

- **Un solo equipo y una sola versión** del juego, del controlador y de Windows.
- **Variabilidad entre sesiones de ±8 %.** C3 midió 20,5 → 17,6 FPS en la sesión 1, 18,9 en la 2 y 19,1 en la 3.
  Dentro de una sesión, las repeticiones coinciden en ±0,2 FPS.
  - Reloj, potencia, temperatura, memoria y modo de presentación fueron idénticos en el estado "lento" y en el
    "rápido". Lo que cambia es el GPUBusy por cuadro (42,4 frente a 38,0 ms con el mismo reloj).
  - Un ciclo de resolución en caliente no fue la causa: en la sesión 3 no cambió nada (19,2 → 19,0), y en la 2
    mejoró (22,6 → 25,2).
  - **La causa no se identificó.** Candidatos no confirmados: otras aplicaciones que usan la iGPU (DWM 2–8 %, una app de escritorio basada en Electron 3–13 % y WebView2 ~1,5 %)
    y la ubicación de los recursos en memoria tras
    recrearlos.
  - Por eso **las cifras de sesiones distintas no son comparables entre sí**, y las de la sesión 1 posteriores
    al estado "lento" (1280×720, 1024×768, FSR, sin AA) son aproximadas.
- **Corridas únicas:** la mayoría de las configuraciones se midieron una vez. P2 + CAS Calidad tiene una sola
  corrida válida.
- **Escalas de CAS supuestas:** el juego no informa la resolución interna de CAS, así que el modelo de costo fijo
  más costo por píxel es aproximado.
- **Penalización de PresentMon no aislada:** el FPS que mide PresentMon queda 3–4 % por debajo del que informa el juego,
  pero su costo propio sobre el juego quedó por debajo de la variabilidad entre sesiones y no se pudo separar.
- **Pérdida de foco:** si otra ventana toma el teclado durante la carrera, el juego marca la corrida como
  "Prueba incorrecta". Esas corridas se señalan y no se usan para conclusiones.
- **PresentMon y aplicaciones UWP:** `--terminate_on_proc_exit` no detectó el cierre del juego, y hubo que
  detenerlo a mano (Ctrl+C). La columna `CPUStartDateTime` vino con un desfase de horas enteras respecto de la
  hora local; `analizar-presentmon-continuo.ps1` lo corrige con `-OffsetH`.
- **Benchmark frente a juego real:** el benchmark es una carrera fija. En mundo abierto, con carga de texturas y
  clima, pueden aparecer tirones que el benchmark no muestra.
- **Calidad visual:** se evaluó a ojo, sin métricas objetivas. Las capturas del juego no se publican porque son
  contenido del juego.

## Datos publicados

En `evidence/rendimiento-etapa2-20261206/`:

| Archivo | Contenido |
|---|---|
| `resultados-benchmark.csv` | Cifras de la pantalla de resultados de cada corrida, con notas |
| `marcas.csv` | Inicio y fin de cada corrida |
| `sensores.csv` | Sensores ADL a 250 ms de toda la sesión (sin zona horaria) |
| `resumen-benchmark*.txt/csv` | Salida de `resumir-benchmark.ps1` |
| `presentmon-resumen.txt` | Salida de `analizar-presentmon-continuo.ps1` (sesión 2) |
| `eventos.txt` | Bitácora de la sesión (cambios de configuración, verificaciones) |

No se publican:

- Los archivos de configuración del juego. La configuración se describe en las tablas de esta guía.
- Las capturas de pantalla del juego.
- La grabación completa de PresentMon y el registro de actividad por proceso, porque listan otras
  aplicaciones del equipo.

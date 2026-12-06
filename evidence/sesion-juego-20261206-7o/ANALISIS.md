# Sesión de juego del 6-dic-2026 con la revisión 7o, comparada con la 7n

**Condiciones de la 7o:**
- Revisión 7o (`DF12B86D…DED7`) en modo de registro normal.
- Smart App Control desactivado a mano por el usuario; Defender, firewall y antitrampas activos.
- Notebook enchufada, con la batería al 99 % (sin cargar).
- Juego abierto de 14:51:56 a 15:13:37 (21 min 41 s).
- Monitoreo pasivo cada 5 s; las cifras excluyen los primeros 150 s.

**Referencia:** la sesión de la 7n del mismo día (`../sesion-juego-20261206/`, 10 min 27 s, con la batería cargándose del 76 % al 84 %).

La comparación estadística sale de `tools/comparar-sesiones.ps1` y está en `../comparacion-7n-7o-20261206.txt`. Se usan bloques de 1 minuto: 8 para la 7n y 19 para la 7o. `z` es la diferencia dividida por el error estándar combinado; |z| < 2 significa que la diferencia está dentro de la variabilidad.

## Resultados

| Métrica (media por minuto ± desvío) | 7n | 7o | Diferencia | z | Lectura |
|---|---|---|---|---|---|
| CPU del juego (% del total) | 18,9 ± 1,8 | 18,9 ± 2,7 | −0,1 | −0,08 | Igual |
| Hilo lógico más cargado (%) | 49,1 ± 3,9 | 49,2 ± 12,6 | +0,1 | 0,04 | Igual |
| CPU del sistema (%) | 19,3 ± 2,6 | 20,4 ± 3,8 | +1,0 | 0,80 | Igual |
| GPU, motor 3D (%) | 96,3 ± 4,3 | 95,4 ± 3,0 | −0,9 | −0,51 | Igual (GPU saturada en ambas) |
| GPU, motor de copia (%) | 1,2 ± 1,0 | 1,4 ± 1,0 | +0,2 | 0,59 | Igual |
| RAM del juego (MB) | 8719 ± 270 | 8552 ± 245 | −168 | −1,52 | Dentro de la variabilidad |
| Memoria compartida de GPU (MB) | 4326 ± 140 | 4190 ± 167 | −136 | −2,18 | Ver nota 1 |
| VRAM dedicada (MB) | 403 ± 26 | 418 ± 8 | +15 | 1,55 | Dentro de la variabilidad |
| RAM libre del sistema (MB) | 5948 ± 106 | 6315 ± 96 | +368 | 8,4 | Ver nota 1 |
| Lectura de páginas desde disco (/s) | 87 ± 72 | 51 ± 83 | −36 | −1,12 | Dentro de la variabilidad |
| Temperatura zona CPU (°C) | 57,0 ± 4,2 | 69,2 ± 5,6 | +12,2 | 6,2 | Ver nota 2 |
| Frecuencia efectiva de la CPU (MHz) | 1530 ± 120 | 1594 ± 309 | +64 | 0,77 | Igual |

**Indicadores de tirones**, contados por muestra de 5 s:

| Indicador | 7n | 7o |
|---|---|---|
| Hilo más cargado ≥ 90 % | 1,4 % | 4,0 % |
| Lectura de páginas ≥ 400/s | 9,9 % | 6,3 % |
| GPU 3D < 85 % | 2,8 % | 9,2 % (nota 3) |
| Muestras sin respuesta | 0 | 0 |

**Escrituras a disco del traductor:**

| | 7n | 7o |
|---|---|---|
| Líneas de registro | 55 913 en 10,5 min | **120** en 21,7 min, todas al iniciar |
| Tamaño del registro | 7,3 MB (≈ 42 MB por hora) | **8,4 KB** |
| Escrituras con `fflush` durante el juego | ≈ 89 por segundo de promedio, picos de 1511 en 1 s | **0** |

Reducción: **99,9 %** del volumen y todas las escrituras durante la partida. En la 7o, el monitor contó 240 líneas porque leyó dos veces el mismo registro al confundir el cierre del proceso con un segundo inicio. Ese error del monitor ya está corregido; el registro real tiene 120 líneas.

**Estabilidad y regresiones:**
- 0 rechazos y 0 avisos del traductor.
- 0 eventos de Windows: sin cierres inesperados ni TDR.
- El juego respondió siempre.
- Las 120 líneas de la 7o son el arranque: 4 dispositivos creados y 86 consultas `CheckFeatureSupport` de formatos que el dispositivo nativo responde con `E_FAIL`. **Las mismas 86 aparecen en la 7n**: son consultas normales del juego, no una regresión.

**Notas:**
1. **RAM libre y memoria compartida:** sus z altos no se pueden atribuir a la 7o.
   - Son métricas que varían lento, y los bloques de 1 minuto están autocorrelacionados, lo que infla z.
   - Dependen del estado del sistema (caché de archivos, otros programas) y de la zona del mapa.
   - La 7o no tiene ningún mecanismo que ahorre cientos de MB: el inventario de patrones de la 7n está acotado a 1024 entradas.
2. **Temperatura:** la diferencia viene de las condiciones, no de la revisión.
   - En la sesión de la 7o la batería estaba llena, así que el APU tenía más potencia disponible: de ahí la frecuencia algo mayor y unos 12 °C más.
   - Además la partida fue el doble de larga y siguió a la de la 7n.
   - Escribir menos no puede subir la temperatura.
3. **GPU 3D < 85 %:** son 16 muestras sueltas. Corresponden a momentos de menor carga gráfica, como menús, pausas o pantallas de carga. Sin tiempos por cuadro no se pueden asociar a tirones.

## Conclusión

- **Mejora real y grande:** las escrituras a disco del traductor bajan un 99,9 %, y durante la partida pasan de ~89 `fflush` por segundo a ninguno.
- **Sin cambio medible:** CPU, GPU, uso de memoria del juego y estabilidad. Todas las diferencias de CPU y GPU tienen |z| < 1. La GPU está saturada (95–96 %) con las dos revisiones, así que el registro no limitaba el rendimiento.
- **Tirones:** el monitor de 5 s no ve cuadros individuales. Los indicadores indirectos no muestran una diferencia consistente: más picos de CPU con la 7o, menos lecturas de disco. La evaluación de fluidez depende de la percepción del usuario y de los mínimos de Game Bar. Para cuantificarla haría falta un registro de tiempos por cuadro.
- **Limitaciones:** una sola partida por revisión, con duración, batería y recorrido distintos. Para afirmar una diferencia de FPS harían falta varias partidas alternadas (`COMPARACION-7n-7o.md`).

**¿Vale la pena desactivar Smart App Control en cada partida?** Con estos datos, **no por rendimiento**.
- La 7o no mejora de forma medible el uso de CPU ni de GPU.
- Lo que gana (unos 42 MB de registro por hora y unas 90 escrituras por segundo en un SSD) es despreciable para el equipo.
- A cambio, el sistema queda sin Smart App Control mientras se juega, hay que acordarse de reactivarlo, y con SAC activo la 7o impide que Forza inicie.

La 7o solo se justificaría si la fluidez percibida mejora de forma clara y repetible. La 7n con SAC activo sigue siendo la opción recomendada para el uso diario.

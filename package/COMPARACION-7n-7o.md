# Comparación 7n contra 7o: costo del registro detallado

Objetivo: cuantificar cuánto rendimiento cuesta el registro detallado. La traducción de barreras es
la misma en las dos revisiones; solo cambia el registro.

## Restricción: Smart App Control

Con Smart App Control activo, Windows bloquea la DLL de la 7o (ver `docs/es/INVESTIGACION-SAC.md` en
el repositorio). Para que las condiciones sean equivalentes, **todas** las partidas de la
comparación tienen que correr con SAC en el mismo estado. Desactivarlo y volver a activarlo es
decisión tuya y se hace a mano. Defender, el firewall y el antitrampas quedan activos siempre.
Smart App Control solo actúa al cargar la DLL, así que no se espera que afecte los FPS una vez
dentro del juego.

## Configuraciones

| Código | Instalación | Qué aísla |
|---|---|---|
| **A** | `Instalar.cmd -Revision 7o` (registro normal) | Base sin registro detallado |
| **B** | `Instalar.cmd -Revision 7o -Diagnostico` (registro detallado) | Misma DLL que A; solo cambia el registro. **Es la comparación más limpia.** |
| **C** | `Instalar.cmd -Revision 7n` | Referencia: la DLL de uso diario. Debería parecerse a B. |

## Condiciones fijas

- Notebook enchufada y **con la batería ya al 100 %**: cargar mientras se juega consume parte de la potencia del APU.
- Modo de energía "Mejor rendimiento"; el mismo durante toda la comparación.
- Mismos ajustes gráficos y resolución, anotados. Sin otros programas abiertos.
- La misma ruta y el mismo horario de juego. No cambies de ventana: Forza se pausa al perder el foco y eso altera los números.
- Cerrá el juego entre partidas. Esperá 2 minutos antes de la siguiente para que la temperatura se parezca.

## Orden de las partidas

Alternado, para repartir la deriva térmica y de fondo entre las tres configuraciones:
**A, B, C, A, B, C** (al menos dos partidas por configuración; tres si la diferencia es chica).

Cada partida:

1. Cerrá Forza e instalá la configuración (tabla de arriba).
2. Ejecutá `MonitorPasivo.cmd -Etiqueta "A1"` (o `B1`, `C1`, …).
3. Abrí Forza desde la app Xbox y recorré la ruta durante 10 minutos.
4. Anotá en una hoja el FPS promedio y el mínimo del widget **Rendimiento** de Xbox Game Bar, a partir del minuto 3.
5. Cerrá el juego. El monitor guarda la evidencia en `Documentos\Fz6Vega\sesiones\` y muestra el resumen.

## Qué comparar

| Medida | Fuente |
|---|---|
| FPS promedio y mínimo | Game Bar (anotado) |
| CPU del juego e hilo más cargado | `resumen-en-juego.txt` |
| GPU 3D | `resumen-en-juego.txt` |
| Líneas de registro y tamaño del log | `fin.txt` y `proxy-<PID>.log` |
| Estabilidad (rechazos, eventos) | `fin.txt`, `eventos-*.txt` |

**Criterio:** el registro detallado tiene costo medible solo si la diferencia de FPS promedio entre
A y B es mayor que la diferencia entre dos partidas de la misma configuración (A1 contra A2).

## Qué se espera

- Por la medición del 6-dic, la GPU está al 96–100 %. El registro cuesta unos 6 µs por línea, lo que suma ≈0,35 s de CPU en 10 minutos.
- Lo previsible es que **la diferencia en FPS promedio quede dentro del ruido**.
- Si aparece una diferencia, es más probable en los tirones al cargar zonas nuevas (hilos de streaming) que en el promedio.
- Game Bar no exporta tiempos por cuadro. Para medir tirones con precisión haría falta un registrador de tiempos por cuadro, como PresentMon de Intel. Requiere descargarlo y no forma parte de este paquete.

## Después de comparar

- Volvé a activar Smart App Control.
- Reinstalá la 7n (`Instalar.cmd`), la única que carga con SAC activo.

# Procedimiento de medición: FPS, GPU, RAM y estabilidad

Sirve para comparar sesiones (por ejemplo, la 7n con la 7o, o antes y después de cambiar un ajuste
gráfico) con condiciones repetibles. Ninguna herramienta de este procedimiento cambia la
configuración del juego ni de Windows.

## Qué se mide y con qué

| Dato | Herramienta |
|---|---|
| FPS promedio y 1 % más bajo | Xbox Game Bar, widget **Rendimiento** (`Win + G`) |
| CPU y RAM del juego, RAM libre del sistema | `MedirRendimiento.cmd` |
| GPU motor 3D, copia y cómputo (%), VRAM dedicada y compartida | `MedirRendimiento.cmd` (contadores de GPU de Windows) |
| Estabilidad: cierres, reinicios del controlador (TDR), juego sin responder, barreras rechazadas | `MedirRendimiento.cmd` (eventos de Windows y registro del proxy) |

En la Vega la "VRAM dedicada" es chica (unos 512 MB reservados por la BIOS); la mayor parte de la
memoria de video aparece como **compartida**, que sale de la RAM del sistema.

## Preparación (siempre igual)

1. Enchufá la notebook y usá el mismo plan de energía en todas las sesiones.
2. Cerrá navegadores y programas pesados. Dejá abierto solo lo necesario.
3. Usá los mismos ajustes gráficos y la misma resolución, y anotalos.
4. Elegí un recorrido fijo y repetible (por ejemplo, la misma ruta desde el mismo festival, o
   el banco de pruebas del juego si está disponible).
5. Anotá la revisión del parche y el nivel de registro (`Comprobar.cmd` los muestra).

## Sesión de medición

1. Ejecutá `MedirRendimiento.cmd`. Opciones:
   ```
   MedirRendimiento.cmd -Minutos 10 -Intervalo 2 -Etiqueta "7o ruta costera alto"
   ```
   El script espera hasta 5 minutos a que aparezca el juego.
2. Iniciá Forza desde la app Xbox, como siempre.
3. Al entrar al mundo, abrí Xbox Game Bar (`Win + G`), fijá el widget **Rendimiento** y, en sus
   opciones, activá la vista de FPS. Cerrá Game Bar con `Win + G` (el widget fijado queda visible).
4. Esperá 1 minuto sin medir FPS (el juego compila sombreadores y carga el entorno).
5. Recorré la ruta. Anotá el FPS promedio y el mínimo que muestra el widget, o usá su gráfico de
   los últimos 60 segundos.
6. La medición termina sola al cumplirse `-Minutos` o al cerrar el juego. No cambies de ventana
   durante la medición: Forza se pausa al perder el foco y eso altera los números.

## Resultados

En `Documentos\Fz6Vega\mediciones\`:

- `medicion-<fecha>.csv`: una fila por muestra (segundos, CPU %, RAM, memoria privada, GPU 3D,
  copia y cómputo, VRAM dedicada y compartida, RAM libre del sistema, si el juego responde).
  Se abre con Excel.
- `medicion-<fecha>.txt`: resumen con promedio, mínimo y máximo, y la parte de estabilidad.

Agregá a mano al resumen los FPS de Game Bar.

## Cómo interpretar

- **GPU 3D cerca de 100 %:** el límite es la GPU; bajar resolución o calidad debería subir los FPS.
- **GPU 3D baja y CPU alta:** el límite es el procesador o la sincronización.
- **RAM libre del sistema por debajo de ~1 GB o VRAM compartida en aumento constante:** presión de
  memoria; puede causar tirones.
- **Estabilidad:** debe dar 0 cierres inesperados, 0 reinicios del controlador (TDR), 0 muestras sin
  respuesta y 0 barreras rechazadas. Con barreras rechazadas, guardá el registro del proxy que
  indica `Comprobar.cmd` y repetí con el modo detallado (`Diagnostico.cmd -Activar`, solo 7o).

## Comparar revisiones o el modo de diagnóstico

Hacé al menos tres sesiones por configuración, con la misma ruta, y compará los promedios:

1. 7n (registro detallado fijo)
2. 7o en modo normal
3. 7o en modo detallado (opcional, para medir el costo del diagnóstico)

Para cambiar de revisión: cerrá el juego, ejecutá `Instalar.cmd -Revision 7n` o
`Instalar.cmd -Revision 7o` y volvé a medir.

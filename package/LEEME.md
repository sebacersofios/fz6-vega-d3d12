# Parche Fz6 Vega: Forza Horizon 6 en Radeon Vega (Ryzen 7 5800U)

Forza Horizon 6 usa *Enhanced Barriers* de Direct3D 12, que el controlador de la Radeon Vega no
ofrece; sin el parche el juego se cierra al iniciar con el error **FHE11**. El parche es una
`d3d12.dll` que se coloca en la carpeta del juego y traduce esas barreras a las barreras clásicas
que la Vega sí entiende. No modifica el ejecutable del juego, el antitrampas, Defender, el firewall
ni ninguna otra protección de Windows: solo copia, verifica y quita esa DLL.

> **Antes de nada: hay que ampliar la RAM. Con los 8 GB de fábrica no tiene soporte.** En estas
> notebooks la RAM también es la memoria de video de la Vega. Funcionó con 24 GB (ver Requisitos).

Todo funciona sin Claude ni Codex: basta con hacer doble clic en los archivos `.cmd`.

## Requisitos y alcance probado

- **Hay que ampliar la RAM: con los 8 GB de fábrica no tiene soporte.** En una APU, la RAM también es
  la memoria de video de la Vega. Funcionó en una notebook ampliada
  a **24 GB de RAM** (8 + 16), y no con los 8 GB con los que suelen venir estos equipos.
  - La Vega tiene solo 512 MB de memoria dedicada. Windows le deja usar hasta la mitad de la RAM
    como memoria de video compartida: 11,9 GB en este equipo, según dxdiag.
  - Durante la partida, el juego usó unos 4,3 GB de esa memoria compartida y unos 8,7 GB de RAM.
  - Con 8 GB de RAM la GPU tendría unos 4 GB compartidos, menos de lo que usó acá.
  - **No sabemos si funciona en un equipo de fábrica con 8 GB: no se probó.** Con 16 GB tampoco.
- Solo se probó en una Radeon Vega 8 (Ryzen 7 5800U, controlador AMD 31.0.21927.6001) con Forza
  Horizon 6 3.498.592.0, instalado desde la Store en `C:\XboxGames\Forza Horizon 6\Content`. Otras
  GPU, controladores o versiones del juego no están probados.
- **Antitrampas:** en las partidas de prueba no hubo problemas, pero no se puede garantizar cómo
  reacciona ante una DLL ajena dentro del juego, sobre todo en línea. Lo usás bajo tu propio riesgo.

## Contenido

| Archivo | Para qué sirve |
|---|---|
| `Instalar.cmd` | Instala el parche (revisión predeterminada de `paquete.json`). |
| `Desinstalar.cmd` | Quita el parche y deja el juego como lo instaló la Store. |
| `Comprobar.cmd` | Estado del parche, **detección de actualizaciones del juego** y de bloqueos de Windows. |
| `IniciarForza.cmd` | Comprueba y, si todo está en orden, abre Forza (igual que desde la app Xbox). |
| `Diagnostico.cmd` | Activa o desactiva el registro detallado (solo revisión 7o). |
| `MedirRendimiento.cmd` | Registra CPU, RAM, GPU y estabilidad mientras jugás (ver `PROCEDIMIENTO-MEDICION.md`). |
| `MonitorPasivo.cmd` | Monitoreo pasivo más completo (también temperaturas, memoria compartida y errores del traductor); guarda la evidencia en `Documentos\Fz6Vega\sesiones`. |
| `COMPARACION-7n-7o.md` | Procedimiento para medir el costo del registro detallado. |
| `dll\7n\`, `dll\7o\` | Las dos revisiones de la DLL. `SHA256SUMS.txt` tiene sus huellas. |
| `scripts\` | Los scripts de PowerShell que ejecutan los `.cmd`. |
| `paquete.json` | Configuración: carpeta del juego, revisiones y versión del juego validada. |

Los `.cmd` ejecutan Windows PowerShell con `-ExecutionPolicy Bypass` solo para ese proceso; no
cambian la directiva de ejecución del sistema. No necesitan permisos de administrador.

## Revisiones

- **7n (predeterminada y recomendada):** primera versión funcional (intento 19, y 10 minutos sin
  errores el 6-dic). **Carga con Smart App Control activo.** Escribe un registro detallado de unas
  6000 líneas por minuto (≈ 42 MB por hora); según las mediciones, no afecta el rendimiento.
- **7o (variante con registro optimizado):** la misma traducción que la 7n, con el registro reducido
  a unas pocas líneas (arranque, advertencias y rechazos) y un modo de diagnóstico detallado
  opcional. Jugó 22 minutos sin errores el 6-dic.
  - Frente a la 7n, reduce un 99,9 % las escrituras del registro.
  - **No mostró mejoras de rendimiento concluyentes:** el uso de CPU y GPU no cambió de forma medible, y no se percibió diferencia de fluidez (ver `docs/es/INFORME-RENDIMIENTO.md` en el repositorio). Los FPS y los tiempos por cuadro no se midieron directamente.
  - **Smart App Control la bloquea**: solo funciona con SAC desactivado (ver la rutina más abajo).

La revisión que instala `Instalar.cmd` sin parámetros es la de `revisionPredeterminada` en
`paquete.json` (la 7n). Para elegir otra:

```
Instalar.cmd -Revision 7o
Instalar.cmd -Revision 7n
```

La 7n también queda guardada, sin cambios y de solo lectura, en
`outputs\compilaciones\07n-lectura-profundidad` y en la etiqueta git `vega-7n-funcional`.

## Uso diario

1. Cerrá Forza si está abierto.
2. **Instalar:** doble clic en `Instalar.cmd`. El instalador:
   - verifica la huella SHA-256 de la DLL del paquete;
   - compara la versión del juego con la validada y **avisa antes de instalar** si cambió;
   - comprueba que Windows permita cargar la DLL (Smart App Control) sin cambiar nada;
   - solo reemplaza una `d3d12.dll` existente si es de este parche;
   - copia, verifica la copia y anota todo en `%LOCALAPPDATA%\Fz6Vega\bitacora.txt`.
3. **Jugar:** abrí Forza Horizon 6 **normalmente desde la app Xbox o el menú Inicio**. El parche
   queda instalado entre partidas; no hace falta repetir nada. También podés usar
   `IniciarForza.cmd`, que primero comprueba el estado.
4. **Desinstalar:** doble clic en `Desinstalar.cmd`. Solo borra la DLL si su huella es de este
   parche. Sin el parche el juego vuelve a dar FHE11 en esta GPU.

Forza se pausa cuando su ventana pierde el foco: es comportamiento del juego, no del parche.

## Actualizaciones del juego

El parche se validó con **Forza Horizon 6 3.498.592.0** (Agility SDK 1.619.2). Una actualización
puede cambiar cómo el juego usa Direct3D 12 y provocar un error al iniciar o barreras rechazadas.

- `Comprobar.cmd` compara la versión instalada, el tamaño de `forzahorizon6.exe` y la huella del
  Agility SDK del juego con la versión validada. Si el juego se actualizó **después** de instalar
  el parche, también lo indica y ofrece desinstalarlo.
- `Instalar.cmd` hace la misma comparación y, si la versión no está validada, se detiene y pide
  escribir `SI` para continuar.
- Recomendación: después de cada actualización de la Store, ejecutá `Comprobar.cmd` antes de jugar.
  Si la versión no está validada, podés probar igual. Si el juego falla al iniciar, ejecutá
  `Desinstalar.cmd` y guardá el último registro del proxy (`%TEMP%\fz6-vega-<PID>.log`) para
  analizarlo.

Las actualizaciones de la Store pueden borrar o conservar la `d3d12.dll`; `Comprobar.cmd` muestra
cuál de los dos casos ocurrió.

## Registro y modo de diagnóstico

Cada partida con el parche escribe `%TEMP%\fz6-vega-<PID>.log`.

- **Normal (solo 7o):** pocas líneas: arranque, adaptador, advertencias y barreras
  rechazadas.
- **Detallado:** traza cada creación de recurso y cada patrón de barreras nuevo; sirve para
  investigar un fallo, pero es más lento. Se activa con `Diagnostico.cmd -Activar`, con
  `Instalar.cmd -Revision 7o -Diagnostico`, o con la variable de entorno `FZ6_VEGA_DIAGNOSTICO=1`.
  Se desactiva con `Diagnostico.cmd -Desactivar`. El nivel se lee al iniciar el juego.
- La 7n siempre registra en modo detallado.

`Comprobar.cmd -LimpiarRegistros -Dias 14` borra los registros con más de 14 días.

## Rutina con la 7o y Smart App Control (opcional)

Para el uso diario se recomienda la 7n, que no requiere nada de esto. La DLL de la 7o no tiene
firma, y Smart App Control la bloquea (ver `docs/es/INVESTIGACION-SAC.md`). Si igual querés usarla:

1. **Antes de jugar:** desactivá Smart App Control a mano en Seguridad de Windows →
   Control de aplicaciones y navegador. Si querés, ejecutá `Comprobar.cmd`: la prueba de carga
   tiene que decir "se carga correctamente".
2. **Jugá** normalmente desde la app Xbox. La 7o no necesita reinstalarse entre partidas.
3. **Al terminar:** volvé a activar Smart App Control.

Mientras Smart App Control esté activo, **Forza no inicia con la 7o instalada**. `Comprobar.cmd`
lo avisa. Para jugar sin desactivarlo, instalá la 7n:

```
Instalar.cmd -Revision 7n
```

Para volver a la 7o, con SAC desactivado: `Instalar.cmd` (o `Instalar.cmd -Revision 7o`).

## Smart App Control

Smart App Control puede bloquear una DLL sin firma que no reconoce (error 4551, 0x800711C7). El
instalador y `Comprobar.cmd` hacen una prueba de carga y lo informan; **nunca cambian la
configuración de seguridad**. Si una revisión está bloqueada, el instalador no la instala y sugiere
la revisión validada. Cambiar Smart App Control es decisión tuya y se hace a mano desde
Seguridad de Windows.

## Solución de problemas

| Síntoma | Qué hacer |
|---|---|
| FHE11 al iniciar | El parche no está instalado o la DLL fue bloqueada: `Comprobar.cmd`. |
| "BLOQUEADA por el Control de aplicaciones" | Instalá la otra revisión (`Instalar.cmd -Revision 7n`). |
| "VERSIÓN NO VALIDADA" | El juego se actualizó: ver la sección de actualizaciones. |
| El juego se cierra durante la partida | `Comprobar.cmd` muestra si hubo barreras rechazadas; guardá ese registro. |
| "no es una DLL de este parche" | Hay una `d3d12.dll` ajena en la carpeta del juego; el parche no la toca. |

## Archivos que el parche crea

- `C:\XboxGames\Forza Horizon 6\Content\d3d12.dll` (la DLL instalada)
- `C:\XboxGames\Forza Horizon 6\Content\fz6-vega-diagnostico.txt` (solo en modo detallado)
- `%LOCALAPPDATA%\Fz6Vega\instalacion.json` y `bitacora.txt`
- `%TEMP%\fz6-vega-<PID>.log` (registro de cada partida)
- `Documentos\Fz6Vega\mediciones\` (solo si usás `MedirRendimiento.cmd`)

Código fuente, documentación y evidencia: https://github.com/sebacersofios/fz6-vega-d3d12

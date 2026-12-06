> Registro de desarrollo original (traspaso entre sesiones de Codex y Claude Code), anonimizado. Las rutas `outputs/`, `registros/` y `work/` se refieren al espacio de trabajo local; la evidencia publicada está en `evidence/`.

# Forza Horizon 6 en Radeon Vega

Actualizado el 6 de diciembre de 2026 (Argentina) por Claude Code, que continúa el trabajo de Codex. **Intento 19 (rev. 7n): el mundo cargó y se condujo en tiempo real.** Recorrido de la sesión: revisión integral (7l, int. 17), 7m (rechazo del 17), 7n (rechazo del 18), int. 19 sin rechazos. Siguiente intento: 20. Este archivo sirve para retomar con Claude Code o con Codex sin repetir investigaciones.

**Informe técnico de la investigación sobre colas y streaming:** `INFORME-intento16-colas.md` (en la raíz y en `docs/` del repositorio).

## Publicación en GitHub (6-dic-2026): etapa de desarrollo y validación cerrada

- **Decisión final del usuario:**
  - la **7n queda predeterminada y recomendada**: está instalada y Smart App Control se reactiva;
  - la 7o queda como variante con registro optimizado, sin mejoras de rendimiento concluyentes; el usuario no percibió diferencia de fluidez;
  - no se optimiza más el traductor ni se hacen cambios funcionales.
- **Repositorio público:** https://github.com/sebacersofios/fz6-vega-d3d12, licencia MIT, autor `sebacersofios` con correo noreply de GitHub.
  - Historial nuevo de dos commits, con las etiquetas `rev-7n` (`proxy.cpp` de la 7n) y `rev-7o`.
  - Árbol local en `publicacion/fz6-vega-d3d12/`. Lo arma el script de la sesión `armar-publicacion.ps1`, que copia, anonimiza y agrega `README.md`, `LICENSE` y `NOTICE.md` desde `work/fz6-proxy-vega/publicacion/`. Ese script borra el destino, así que para actualizar hay que armar en una carpeta aparte y sincronizar excluyendo `.git`.
- **Auditoría de licencias:**
  - `IMXNOOBX/fz6-proxy` y su origen `Megadroidgames/...` **no tienen licencia**, así que no se publica ningún archivo suyo (`src/`, `caps/`, `tests/`, READMEs, workflows).
  - `src/proxy/proxy.def` se reemplazó por `vega/d3d12.def`, regenerada desde la tabla de exportaciones del `d3d12.dll` de Windows. La tabla compilada es idéntica a la de la 7n; `build-vega.ps1` ya la usa.
  - `forwarders.S` es una implementación GNU distinta; solo coinciden los identificadores de la API.
  - Las DLL enlazan estáticamente winpthreads (MIT/BSD), el runtime de mingw-w64 y libgcc/libstdc++ (excepción de runtime de GCC); sus licencias van en `package/THIRD-PARTY-LICENSES/`.
- **Anonimización:** rutas locales, usuario, nombre del equipo y correos reemplazados (`<workspace>`, `%USERPROFILE%`, `<host>`…). No se publicaron capturas del juego ni archivos del juego. Se escanearon las dos revisiones del historial: 0 coincidencias de datos personales o credenciales.
- **Scripts de prueba:** `scripts/test-*.ps1` ahora usan rutas relativas al repositorio (`bld/`, `out/`). Hay un lanzador nuevo, `scripts/run-bench.ps1`.

## Sesión de juego del 6-dic con la 7o y comparación con la 7n

Decisión del usuario: probar la **7o como revisión de uso diario**.
- Se juega con SAC desactivado a mano y se reactiva al terminar.
- `paquete.json` → `revisionPredeterminada` = `7o`; la 7n queda como respaldo.
- Comprobar.cmd ahora explica qué hacer si la prueba de carga da 4551.
- El LEEME tiene la "Rutina con la 7o y Smart App Control".

**Partida con la 7o:** 21,7 min, modo normal, batería llena. Evidencia en `outputs/sesion-juego-20261206-7o/` (copia en `evidence/`), con `ANALISIS.md`.
- **Estabilidad:** 0 rechazos, 0 eventos, el juego respondió siempre.
- **Registro:** 120 líneas y 8,4 KB, todas al iniciar. Incluye 86 `CheckFeatureSupport feature=3 hr=80004005`, que también están en la 7n (consultas normales de formatos).

**Comparación con la 7n** (`tools/comparar-sesiones.ps1`, `outputs/comparacion-7n-7o-20261206.txt`):
- CPU 18,9 contra 18,9 %; GPU 96,3 contra 95,4 %; |z| < 1, sin diferencia medible.
- Escrituras a disco −99,9 %.
- Tirones: no medibles con muestreo de 5 s.
- Temperatura +12 °C y RAM libre +368 MB: se explican por las condiciones (batería llena, duración), no por la revisión.

**Recomendación dada al usuario:** no vale desactivar SAC solo por rendimiento. La decisión final depende de la fluidez que perciba él.

Resumen para GitHub en `docs/es/INFORME-RENDIMIENTO.md`; faltan los FPS de Game Bar y los ajustes gráficos.

El monitor ahora ignora el PID ya medido: antes contó como segundo inicio el proceso que se estaba cerrando.

## Sesión de juego del 6-dic (7n instalada para uso diario, SAC activo)

Fuente: `outputs/sesion-juego-20261206/` (también en `evidence/sesion-juego-20261206/` del repositorio), con `ANALISIS.md`.

- **Partida:** 10,5 min, jugada por el usuario, con la notebook enchufada. Monitoreo pasivo con `tools/monitor-pasivo.ps1`.
- **Estabilidad:**
  - 0 rechazos del traductor;
  - el juego respondió siempre;
  - sin eventos de Windows (sin TDR ni cierres inesperados).
- **Cuello de botella: la GPU.**
  - Motor 3D al 96 % de promedio y 100 % en la mediana.
  - CPU del juego al 19 %; hilo más cargado al 49 %; CPU a ~1,5 GHz por el presupuesto de potencia compartido.
  - RAM del juego 8,7 GB; memoria de GPU compartida 4,3 GB y dedicada 402 MB de 512; 5,9 GB libres.
  - Sin limitación térmica: zona de la CPU a 57 °C en juego y 84 °C de pico durante la carga.
  - La RAM es asimétrica (8 + 16 GB): probable límite de ancho de banda, no medido.
- **Registro detallado de la 7n:**
  - 55 913 líneas, 7,3 MB (91 % `CreatePlacedResource2`).
  - El microbanco `tools/costo-registro.ps1` mide 6,2 µs por línea: ≈0,35 s de CPU por sesión.
  - Con dos hilos escribiendo a la vez, la espera por el lock llega a ~10 ms.
  - Impacto esperado en FPS: dentro del ruido. Medirlo con `package/COMPARACION-7n-7o.md`, que requiere SAC desactivado a mano para todas las partidas.
- **Smart App Control:** ver `docs/es/INVESTIGACION-SAC.md`.
  - La decisión es la predicción de la nube por hash para DLL sin firma.
  - No hay excepciones por archivo.
  - La única vía estable es un certificado de firma de una CA pública, que es pago y que el usuario descartó.
  - La 7n queda para uso diario.
- **FPS:** los leyó el usuario en Game Bar. Pendiente agregarlos a `ANALISIS.md` cuando los pase.

## Etapa actual: instalación, mantenimiento y optimización (desde el 6-dic-2026)

El desarrollo de compatibilidad queda **cerrado por decisión del usuario**. No se hacen nuevos intentos en el juego salvo que una actualización lo requiera. Las pruebas de FPS, rendimiento y conducción las hace el usuario.

- **7n = referencia funcional, intacta:** etiqueta git `vega-7n-funcional` → `7f5dcc8`; DLL de solo lectura en `outputs/compilaciones/07n-lectura-profundidad` (verificada contra `SHA256SUMS.txt`).
- **Rev. 7o** (commit `fb02b10`, DLL `DF12B86DA1811D3FB1229D6296CF4A4E4F8D2252B61C0C10E25A3D0A20CDDED7`, `outputs/compilaciones/07o-registro-reducido`): misma traducción que la 7n, solo cambia el registro.
  - **Normal** (predeterminado): arranque, advertencias, fallos y rechazos.
  - **Detallado** (comportamiento de la 7n): archivo `fz6-vega-diagnostico.txt` junto a la DLL o `FZ6_VEGA_DIAGNOSTICO=1`.
  - En el intento 19, el 80 % de las líneas eran "CreatePlacedResource2 native", cada una con `fflush` bajo un mutex.
  - **Bancos**, con SAC desactivado a mano por el usuario: Agility 25 PASS, capa de depuración 26 PASS, detallado 25 PASS, 0 rechazos. Las líneas PASS son idénticas a las de la 7n.
  - El registro del banco pasa de 597 líneas (detallado) a 9 (normal).
  - **Sin prueba en el juego.** Con SAC activo, Windows la bloquea (0x800711C7, error 4551): comprobado antes y otra vez tras reactivar SAC el 6-dic. La 7n carga con SAC activo. Por eso la revisión predeterminada del paquete sigue siendo la 7n; la 7o solo sirve con SAC desactivado.
- **Paquete de uso cotidiano:** fuentes en `work/fz6-proxy-vega/paquete/`; se arma con `construir-paquete.ps1` en `outputs/Fz6Vega-parche/`.
  - El constructor convierte los `.ps1` a UTF-8 con BOM (para Windows PowerShell 5.1) y verifica las DLL contra `paquete.json`.
  - `.cmd` con doble clic: `Instalar`, `Desinstalar`, `Comprobar` (versión del juego frente a la validada y frente a la instalada, SAC solo informativo, prueba de carga, rechazos del último registro), `IniciarForza` (inicia por `shell:AppsFolder\Microsoft.ForteBaseGame_8wekyb3d8bbwe!Forzahorizon6`), `Diagnostico`, `MedirRendimiento`.
  - Documentación: `LEEME.md` y `PROCEDIMIENTO-MEDICION.md`.
  - Estado en `%LOCALAPPDATA%\Fz6Vega\` (`instalacion.json`, `bitacora.txt`).
- **Huella validada del juego** (`paquete.json` → `juegoValidado`): versión 3.498.592.0, `forzahorizon6.exe` de 184 323 584 bytes, Agility 1.619.2.0.20260415.2, SHA256 `90770BC8…F101`.
  - Para validar una versión nueva, actualizar esos campos después de probarla.
- **Probado (6-dic):** ciclo instalar 7o → diagnóstico on/off → comprobar → desinstalar; la carpeta del juego quedó limpia. Con un `paquete.json` simulado de otra versión, el instalador avisó, se canceló sin modificar nada y `Comprobar` mostró "VERSIÓN NO VALIDADA".

## Estado actual (leer primero)

- **Punto más avanzado en el juego: intento 19, mundo cargado y conducción en tiempo real.** Tras `Continuar` cargó el mundo, corrieron las escenas de introducción (puente, festival) y se tomó el control de un Nissan GT-R en "Explora Japón": acelerador y dirección respondieron, hasta 99 km/h, campo con el Fuji de fondo y vuelta a la ruta. Log: 26 098 líneas, **0 rechazos**, sin `DeviceRemoved`, 38 correcciones de estado; Forza respondía con ~8 GB de memoria. Salida desde el menú. **FPS sin medir** (no hay contador confiable; a la vista, movimiento fluido). Capturas en `outputs/capturas-intento-19/`. Flujo: título → `Entrar` → `Continuar` (Enter) → carga del mundo. Video: 1024×768, preajuste "Baja", TAA.
- **Última revisión funcional: 7n**, commit `7f5dcc8`, DLL `3083704A33DEF84D98AD92899777C39732AB3CFCFFE6CE11EC699AA8CC26A227` (`outputs/compilaciones/07n-lectura-profundidad`). Validada en el juego (int. 19: mundo y conducción) y en los bancos (25 PASS Agility, 26 PASS capa de depuración sin mensajes). La 7o (registro reducido) está validada solo en bancos; ver "Etapa actual".
- Revisión 7k (`7abe411`, `441DF89D…D2A51`): base anterior, hasta la carga del mundo.
- **Revisión 7l** (`969f419`, DLL `EB817367…D2D257`, `outputs/compilaciones/07l-streaming`): ejecutada en el intento 17; resolvió el bloqueo del 16 y llegó más lejos.
- **Revisión 7m** (`fc9b65e`, DLL `9A1F0D3E…2CEFFB`, `outputs/compilaciones/07m-common-promocion`): ejecutada en el intento 18; resolvió el rechazo del 17.
- **Bloqueo del intento 18 (FHE01 `99ca43b0`):** cola directa, búfer de profundidad R32_TYPELESS comprometido: `DEPTH_STENCIL_WRITE→DIRECT_QUEUE_GENERIC_READ` con acceso `DEPTH_STENCIL_READ|SHADER_RESOURCE`. El estado legado `GENERIC_READ` no incluye `DEPTH_READ`. **Rev. 7n:** en layouts GENERIC_READ, si su estado no cubre las lecturas pedidas, se usa el estado legado de esas lecturas (`DEPTH_READ|NON_PIXEL|PIXEL_SHADER_RESOURCE`); `AccessAfter` acota los accesos hasta la próxima barrera. Banco `RunDepthRead` (falla con la 7m, pasa con la 7n). Log: `outputs/d3d12-vega-mosaicos-18.log`.
- **Bloqueo del intento 17 (FHE01 `518341f3`):** en la cola de copia, activación `UNDEFINED→COMMON` con acceso `COPY_DEST` (`SyncBefore=NONE`, recurso completo) de una textura **colocada** BC4 (formato 80, 11 mips, 2 capas, `flags=0`, creada con `CreatePlacedResource2` en `COMMON`, heap con flags 0x44). El traductor exigía que el estado del layout `COMMON` contuviera `COPY_DEST`. **Rev. 7m:** en layouts `COMMON`, los accesos SR/COPY_SOURCE/COPY_DEST equivalen a `COMMON` + promoción implícita (documentada para texturas sin acceso simultáneo): en directa y cómputo se hace explícita; en la cola de copia la textura queda en `COMMON` y la copia la promueve. Un primer intento de hacerla explícita también en copia lo rechazó la capa de depuración (espera el layout `COMMON` en colas de copia); por eso la diferencia. Banco `RunPlacedCopy` (falla con la 7l, pasa con la 7m). Log: `outputs/d3d12-vega-mosaicos-17.log`.
- **Bloqueo del intento 16 (FHE01 `90b09b6f`):** subida por la **cola de copia** de una textura de streaming (reservada BC7, 9 mips, `UNDEFINED→COMMON` en mips 1–8). Lo resuelve la 7l con la clase "textura con decaimiento" (ver abajo). El banco `RunStreaming` reproduce el patrón exacto y verifica los bytes.
- **Cobertura vigente:** los 259 patrones de barreras de los intentos 8–19 (`vega/patterns-8-19.txt`) se traducen (comprobación en tiempo de compilación en `build-vega.ps1`). El intento 19 agregó 9 patrones nuevos, todos traducidos.
- **Control del juego desde Claude:** cuando el foco vuelve a la app de Claude entre acciones, Forza se pausa ("Enfoque de ventana perdido"). Aceptar con Enter, salir del menú con Esc y mantener las teclas (`W` acelerar, `A`/`D` dirección) dentro de una misma tanda de acciones. Se puede desactivar en Configuración → HUD y Jugabilidad.
- **Intento 19 sin helper al final:** el usuario interrumpió la sesión y el helper se detuvo con el juego abierto; la reversión se hizo a mano (hash verificado, `d3d12.dll` eliminada, log archivado) y quedó anotada en `outputs/prueba-vega-mosaicos-19.txt`.
- **Ninguna falla de la Vega:** cada FHC00/FHE01 de esta etapa lo causó un rechazo deliberado del proxy, que envenena la cola ante una barrera sin traducción verificada. No hubo `DeviceRemoved`. FHC00 (contexto `build\vendor\device`) = falló la cola de render; FHE01 (contexto `build\hash del sitio`) = falló otro sitio, p. ej. `Close()` en el hilo de streaming.

## Rev. 7l: revisión integral del traductor (6-dic-2026)

**Modelo nuevo de pasos (`Translation::Step`).** Toda barrera sobre una textura con seguimiento produce un paso por rango de subrecursos. El `StateBefore` legado sale del seguimiento: estado de la lista si ya se tocó en ella; si no, el estado publicado (`Before::tracked`) o el que declara el juego (`Before::declared`, cuando el layout anterior es concreto). En ambos casos se registra un **requisito de inicio de lista**; al enviar, si el estado real difiere, se inserta una corrección. Las correcciones de subrecursos que ninguna lista anterior del lote tocó van en **una lista al inicio** del `ExecuteCommandLists`; el resto, justo antes de la lista que las necesita. Cada estado de corrección se valida para la cola (`queue_state`).

- **Defecto latente corregido:** hasta la 7k, una textura seguida en barreras que no eran activación usaba el `StateBefore` derivado del layout, aunque el estado real fuera otro (p. ej. creada en SR y luego `COMMON→SR` en la directa, o SR de cómputo = `NON_PIXEL` contra SR de la directa). El banco `RunComputeActivation` lo ejerce: inserta una corrección al inicio del lote.
- **Clase "textura con decaimiento" (`marker_decaying`).** Texturas 2D con `ALLOW_SIMULTANEOUS_ACCESS` en `COMMON`: empiezan cada lote en `COMMON`, como manda la regla legada de decaimiento. Entran:
  - texturas de streaming de `CreateReservedResource2`: 2D, 1 muestra, `flags=0`; se crean con `flags|0x20` en `COMMON`; si la creación falla, se vuelve al camino anterior con registro;
  - texturas comprometidas o colocadas que el juego pide simultáneas con layout `UNDEFINED`/`COMMON` (incompatibilidad 9);
  - texturas legadas simultáneas creadas en `COMMON`.
  
  Lecturas → `broad_read(cola)` (directa: `NON_PIXEL|PIXEL|COPY_SOURCE`; cómputo: `NON_PIXEL|COPY_SOURCE`; copia: `COPY_SOURCE`). Las adquisiciones con `SyncBefore=NONE` y las liberaciones con `SyncAfter=NONE` no emiten nada (promoción y decaimiento); la activación con `SyncBefore≠NONE` emite aliasing `(null,R)`.
- **Cola de copia:** los subrecursos tocados en un lote de copia publican `COMMON` (decaimiento); la barrera global en la cola de copia produce aliasing `(null,null)`.
- **Búferes:** barrera con `SYNC_NONE` en un extremo → nada (los búferes siempre decaen/promueven); `SYNC_NONE` sin `NO_ACCESS` se rechaza.
- **Activación** `UNDEFINED→X` en las tres colas y con cualquier rango, con `DiscardResource` por región. RT/DS con alias fuera de la cola directa se rechaza (no hay equivalente legado); las comprometidas no llevan inicialización.
- **Diagnóstico:** ante un rechazo se registran **todas** las barreras sin traducción de la llamada (`Translation::failures`, máx. 64). `Pattern … placed=` ahora es la clase (0 sin seguimiento, 1 seguida, 2 comprometida, 3 con decaimiento) y se agrega `format=`.

**Las 12 incompatibilidades del informe (sección 9):**

| # | Estado en la 7l |
|---|---|
| 1 | Resuelta (clase con decaimiento). Banco `RunStreaming`, ronda 1. |
| 2 | Resuelta: escritura tras escritura → aliasing `(null,null)`; `COPY_DEST→COPY_SOURCE` en copia; varias regiones. Banco `RunStreaming`, ronda 2. |
| 3 | Resuelta: global en copia → aliasing `(null,null)`. Banco `RunCopyQueue`. |
| 4 | Resuelta: barreras de búfer con `SYNC_NONE` no emiten nada. Banco `RunCopyQueue`. |
| 5 | **No implementada:** texturas de streaming con UAV/RT. No observada en los 180 patrones; quedan fuera de la clase y se rechazan con registro. |
| 6 | Resuelta: activación en cómputo. Banco `RunComputeActivation`. |
| 7 | Resuelta: activación con rango parcial y `DiscardResource` por región. Banco `RunPartialActivation`. |
| 8 | **No implementada:** barreras split. Ningún patrón registrado las usa; `BEGIN_ONLY`/`END_ONLY` legados exigen la misma transición en ambas mitades y el seguimiento entre listas no está validado. Siguen rechazándose. |
| 9 | Resuelta para layouts `UNDEFINED`/`COMMON` (clase con decaimiento). Otros layouts iniciales siguen rechazándose. |
| 10–12 | Riesgos de memoria, rendimiento y funciones nativas: solo observación en el intento 17. |

Tampoco se implementaron los formatos castables (sin evidencia de uso).

**Cobertura de patrones:** `vega/pattern_coverage.cpp`, comprobación en tiempo de compilación dentro de `build-vega.ps1`. Recorre los 180 patrones reales de los intentos 8–16 (`vega/patterns-8-19.txt`; los 185 menos 5 artefactos del registro del intento 8). 175 se traducen en su clase registrada. Los 5 restantes son activaciones/desactivaciones RT/DS registradas como "sin seguimiento" en los intentos 11–14; desde la 7j esas texturas se siguen, y el mismo patrón en clase seguida se traduce. Los 21 patrones de textura sin RT/DS/UAV también se traducen como texturas con decaimiento. El inventario: 1 global, 148 de textura en la directa, 1 de textura en copia y 30 de búfer en la directa; ninguno en cómputo y ninguno con acceso simultáneo.

**Smart App Control durante la 7l (SAC=1, activo):**
- la DLL de la 7l (`EB81…`) carga y pasa los bancos con SAC activo;
- la DLL archivada de la 7k (`441D…`) quedó **bloqueada** (`0x800711C7`), así que no se pudo comprobar que `RunStreaming` falle con la 7k;
- un ejecutable nuevo de cobertura (`pattern-coverage.exe`) también quedó bloqueado ("Permission denied"), por eso la cobertura se hace en tiempo de compilación.

## Estado de la instalación y de las protecciones

- **Juego: limpio** tras el intento 19 (reversión manual verificada: sin `d3d12.dll` ni `dxgi.dll` del proxy en `Content`; Agility `1.619.2.0` original).
- **Smart App Control: activo** (`VerifiedAndReputablePolicyState`=1; el usuario lo desactivó a mano solo para los bancos de la 7o el 6-dic y lo reactivó) durante los intentos 17–19; las DLL 7l, 7m y 7n no quedaron bloqueadas. Defender (tiempo real y protección contra alteraciones) y el firewall (tres perfiles) verificados activos tras el intento 19.
- Defender (protección en tiempo real y contra alteraciones), el firewall (los tres perfiles) y el antitrampas siguen activos; nunca se tocaron.

## Smart App Control (SAC): diagnóstico

- El evento CodeIntegrity 3077/3118 (política `VerifiedAndReputableDesktop`, `{0283ac0f-…}`, estado `0xc0e90002`) muestra `DefenderMadeCloudCall=true`, sin nombre de amenaza y sin confianza devuelta. Es una decisión de **reputación desconocida** para cada hash de un binario sin firma, no una detección. Defender analiza cada DLL sin detecciones.
- Resultado por hash (el mismo código fuente puede pasar o no): pasaron `0605…` (7b), `B40E…` (7c), `005E…` (7d) y `8767…` (7f); se bloquearon `7A38…` (7 original), `8D18…` (7e) y `544A…` (7g).
- Decisión del usuario: no recompilar para esquivar el bloqueo, no buscar certificados de pago. Si hace falta, el usuario desactiva SAC a mano y lo reactiva después. Los scripts de prueba ya no exigen SAC=1: registran su valor y abortan si cambia durante la prueba.
- Defender, la protección en tiempo real, el firewall y el antitrampas quedan siempre activos. No se tocan.

## Revisiones de esta sesión (rama `vega/continuacion` en `work/fz6-proxy-vega`)

| Rev. | Commit | DLL SHA-256 | SAC | Bancos | Forza |
|---|---|---|---|---|---|
| 7 (Codex) | `67acf17` | `7A38279C…` | bloqueada | — | — |
| 7b | `46ef140` | `060581F4…3FF3B3` | ok | Agility+Debug ok | Int. 8: 5 min estable en el menú; al avanzar, barrera global `SYNC_ALL/COMMON` rechazada → cierre |
| 7c | `7bdca1f` | `B40E6041…122751` | ok | ok | Int. 9: Configuración inicial; al abrir Ajustes, `SR→UNDEFINED` con `SyncAfter=ALL` rechazada → FHE01 `dfccd978` |
| 7d | `6ff5150` | `005E0546…188E0` | ok | ok | Int. 10: Ajustes, ayudas, shaders 100 %, carga del mundo; `COPY_DEST→COPY_DEST` en textura reservada → FHC00 |
| 7e | `f024207` | `8D18A9A3…D551` | bloqueada | — | — |
| 7f | `ffb458d` | `87678586…CEC30` | ok | ok, incluye COPY_DEST→COPY_DEST en colas de copia, cómputo y directa | Int. 11: Continuar → carga del mundo; `UNDEFINED→RT` DISCARD en textura comprometida → FHC00 |
| 7g | `9d67c3d` | `544A8DB8…80A1C` | bloqueada con SAC activo; ejecutada con SAC desactivado | ok (Agility + Debug) | Int. 12: Continuar → carga del mundo; `UNDEFINED→RT` DISCARD en textura sin seguimiento (`placed=0`) → FHC00 |
| 7h (experimental) | `09ebe9f` | `D86039A8…D5C9D` | ejecutada con SAC desactivado | ok (Agility + Debug) | Int. 13: idéntico al 12; las texturas rechazadas vienen de `CreatePlacedResource2`, no de APIs legadas |
| 7i (diagnóstico) | `78bcc6b` | `228CD796…7BE52` | ejecutada con SAC desactivado | ok | Int. 14: mismo FHC00; el registro por puntero prueba que son texturas MSAA 4x con `tracked=0` por `SampleDesc.Count==1` |
| 7j | `261fa10` | `181F94E8…99C11` | ejecutada con SAC desactivado | ok, incluye `RunMsaa` (RT y DS 4x) | Int. 15: bloqueo MSAA resuelto; nuevo rechazo `activation requires a known state` tras transiciones de subrecurso parciales → FHC00 |
| 7l | `969f419` | `EB817367…D2D257` | ok con SAC activo | 23 PASS Agility, 24 PASS Debug; 180 patrones cubiertos | Int. 17: streaming por cola de copia resuelto (69 texturas, sin rechazos); nuevo rechazo `UNDEFINED→COMMON+COPY_DEST` en textura colocada en la cola de copia → FHE01 `518341f3` |
| 7m | `fc9b65e` | `9A1F0D3E…2CEFFB` | ok con SAC activo | 24 PASS Agility, 25 PASS Debug; 246 patrones cubiertos | Int. 18: textura colocada en copia resuelta; nuevo rechazo `DEPTH_STENCIL_WRITE→DIRECT_QUEUE_GENERIC_READ` (profundidad + SR) → FHE01 `99ca43b0` |
| **7n** (funcional) | `7f5dcc8` | `3083704A…26A227` | ok con SAC activo | 25 PASS Agility, 26 PASS Debug; 250 patrones cubiertos | **Int. 19: mundo cargado y conducción en tiempo real (GT-R, hasta 99 km/h); 0 rechazos en 26 098 líneas** |

Binarios exactos, `fuentes.zip` y `SHA256SUMS.txt` en `outputs/compilaciones/<07b-discard-correccion|07c-global|07d-desactivacion|07e-bloqueada-sac|07f-copias|07g-seguimiento-total|07h-creacion-legada|07i-diagnostico|07j-msaa|07k-subrecursos|07l-streaming|07m-common-promocion|07n-lectura-profundidad|07-bloqueada-sac>`. Registros: `outputs/prueba-vega-mosaicos-N.txt` (bitácora del helper) y `outputs/d3d12-vega-mosaicos-N.log` (proxy), N=8..19. Copias en `evidence/` del repositorio. `outputs/compilaciones/historial-git.txt` mapea las revisiones a sus commits.

**Última revisión funcional: 7n** (`3083…`), en la punta de la rama: mundo y conducción (int. 19). No hay revisión experimental pendiente.

## Traducciones implementadas (estado del código)

`vega/barriers.hpp` es el traductor `constexpr`, verificado en `vega/compile_checks.cpp`. `vega/proxy.cpp` contiene los ganchos, el seguimiento de estado y el envío.

- **Activación de alias** (`UNDEFINED→X`, con DISCARD o sin él, recurso completo, cola directa) en texturas seguidas. El estado anterior sale del seguimiento. Texturas RT: transición a `RENDER_TARGET` + `DiscardResource`. Profundidad: `DEPTH_WRITE` + `DiscardResource`. Resto: sin inicialización, porque su contenido queda indefinido como pide `UNDEFINED`. Las colocadas o reservadas llevan además una barrera de aliasing `(null,R)`; las comprometidas no. **Desde la rev. 7b ya no hay copias de ceros** (antes había ~51 000 copias GPU completas por minuto en el menú).
- **Desactivación** (`X→UNDEFINED`, `AccessAfter=NO_ACCESS`, cualquier `SyncAfter` válido): aliasing `(R,null)` en colocadas o reservadas; nada en comprometidas. El estado legado sigue siendo X.
- **Seguimiento de estado** con private data (`alias_state_key`) por textura, por lista (`AliasList`) y publicado tras `ExecuteCommandLists`. Si el estado previsto al grabar difiere del real al enviar, se inserta una **lista de corrección**: un pool por cola con su propia cerca, transición real→prevista. Desde la 7k el estado es **por subrecurso**, guardado como un vector compacto que se reduce a una entrada si es uniforme. Las activaciones desde estados mixtos emiten una transición por subrecurso, y las correcciones también se hacen por subrecurso. Las barreras split dejan el estado como `known=false`.
- **Barrera global:** `UAV→UAV` produce una UAV nula. Cualquier otra dependencia produce UAV nula + aliasing `(null,null)`, que sobre-sincroniza. Con `SYNC_NONE` en un extremo no se emite nada. En cola de copia se rechaza.
- **Mismo layout con escritura** (`COPY_DEST→COPY_DEST`, etc., textura o búfer) produce aliasing `(null,null)` en las tres colas.
- **Búfer con rango parcial:** transición del búfer completo, un superconjunto de lo pedido.
- **Creación:** `CreatePlacedResource2`, `CreateCommittedResource3` y `CreateReservedResource2` con `UNDEFINED` para texturas 2D (se crean en COMMON y se siguen); el resto, con layout→estado. Desde la 7g se siguen todas las texturas 2D (1 muestra, sin acceso simultáneo) de esas tres APIs. Desde la 7h también las de `CreateCommittedResource/1/2` y `CreatePlacedResource/1` (`track_legacy_texture`, sin cambiar el HRESULT nativo).
- **Registro:** cada patrón de barrera distinto se registra una vez (`Pattern …`, hasta 1024); las activaciones y correcciones, con límite.

- **Desde la 7l:** pasos con estado anterior seguido o declarado, clase con decaimiento, correcciones al inicio del lote, activación en las tres colas y con rango parcial (ver "Rev. 7l"). Esto reemplaza lo dicho arriba donde lo contradiga: la barrera global en copia ya no se rechaza y las texturas simultáneas en `COMMON` ya se aceptan.

### Pendiente o no implementado (rechaza con registro y envenena la cola si aparece)

- Texturas de streaming con UAV o RT (incompatibilidad 5).
- Barreras split (`SYNC_SPLIT`, incompatibilidad 8).
- Texturas simultáneas creadas en un layout distinto de `UNDEFINED`/`COMMON`.
- RT/DS con alias activadas fuera de la cola directa.
- Formatos castables (`NumCastableFormats>0`).
- Texturas 1D o 3D sin seguimiento con barreras que exijan estado conocido.
- Mesh Shaders: la Vega no los tiene; el tier 0 nativo se conserva intacto.
- Rendimiento y memoria en el mundo: sin medir todavía.

## Hipótesis descartadas (no repetir)

- FHE11 inicial no prueba un fallo de Mesh Shaders; la Vega reporta tier 0 nativo y el proxy lo conserva.
- WARP (`d3dconfig`) da FH20x; no es el objetivo. Restaurado.
- El banco nativo `vega-probe.dll` está bloqueado por SAC: no reintentarlo. El banco vigente es `vega/DepthColorProbe.cs`, cargado por `test-vega-isolated.ps1`.
- La inicialización por copia de ceros funcionaba, pero era cara e innecesaria: el estándar exige Clear, Copy o Discard solo para RT y DS.
- Los FHC00/FHE01 de esta etapa no son límites de la Vega: los provoca el proxy al rechazar barreras no traducidas.
- Falsear capacidades, devolver `S_OK` sin trabajo o bajar a 720p no resuelve rechazos de barrera.
- (Int. 13) "La textura RT rechazada viene de una API de creación legada sin gancho": falso. Viene de `CreatePlacedResource2` con layout explícito; la 7h enganchó las legadas sin cambiar el resultado. El problema es por qué esa marca no está al grabar la barrera. (Int. 14) Resuelto: no faltaba la marca por pérdida, sino porque las texturas MSAA quedaban fuera del seguimiento.
- (Int. 14) "La marca de private data se pierde o un `SetPrivateData` falla": falso. `GetPrivateData` devuelve `DXGI_ERROR_NOT_FOUND` porque nunca se registró (`tracked=0`); el dispositivo estaba marcado y el puntero coincide con el de la creación.
- (Int. 16) "FHE01 indica un fallo distinto de la GPU": falso. Lo produce el mismo mecanismo, un rechazo del proxy, pero visto por el hilo de streaming en vez del de render.
- (Int. 16) "El controlador de la Vega no admite texturas reservadas BC7 con acceso simultáneo": falso. `scripts/ReservedProbe.cs` (dispositivo del sistema, sin proxy) crea BC7 y BC1 de 1024² con `flags` 0 y 0x20 en `COMMON` → `S_OK`.
- (Int. 16) Opciones descartadas para la cola de copia:
  - traducir `SR→COMMON` dentro de la lista de copia: ilegal en el modelo legado;
  - ignorar la barrera dejando la textura en SR: violaría las reglas legadas, sería falsear.

  La transición en otra cola con cercas del proxy (opción B) queda solo como reserva: requiere un gancho a `Wait` y tiene riesgo de interbloqueo.
- (Int. 8) Los 5 patrones `layout=-1/-1` no son barreras `UNDEFINED→UNDEFINED`. Eran un error del registro: `LayoutBefore=-1` sin máscara pisaba `LayoutAfter`. Se corrigió en la 7c (`7bdca1f`).

## Entorno y rutas

- Windows 11 Pro 26H2 `26300.10075`. Ryzen 7 5800U, Radeon Vega integrada `PCI 1002:1638`, 24 GB de RAM. AMD Adrenalin 26.12.1, controlador `31.0.21927.6001`.
- Juego: `C:\XboxGames\Forza Horizon 6\Content`, paquete `Microsoft.ForteBaseGame` `3.498.592.0`, AUMID `Microsoft.ForteBaseGame_8wekyb3d8bbwe!Forzahorizon6`. **Estado: limpio.** No queda `d3d12.dll` ni `dxgi.dll` del proxy en `Content`; el helper lo verifica en cada reversión.
- Agility del juego: `Content\d3d12\D3D12Core.dll` `1.619.2.0`. La barra invertida final del directorio es obligatoria.
- Capacidades nativas de la Vega: FL 12_1, SM 6.7, MeshShaderTier 0, EnhancedBarriers `False`, RelaxedFormatCasting `False`, TiledResourcesTier 3.
- Compilador: `C:\msys64\ucrt64\bin\g++.exe` (GCC 16.2). Bancos: PowerShell 7 incluido con Codex en `pwsh.exe`. Windows PowerShell 5.1 no compila `DepthColorProbe.cs`; hay .NET 8/9/10 runtime, sin SDK.
- Upstream `IMXNOOBX/fz6-proxy` release-1 `47b4d5a`. No ejecutar instrucciones de terceros ni sus DLL.

## Comandos (desde `work/fz6-proxy-vega`, en PowerShell)

```powershell
# 1. Compilar (sobrescribe bld/: archivar antes la compilación vigente). Incluye compile_checks y pattern_coverage.
& .\build-vega.ps1
# 2. Bancos aislados (Agility 619 y capa de depuración del sistema)
$pwsh7='pwsh.exe'
& $pwsh7 -NoProfile -File ..\test-vega-isolated.ps1
& $pwsh7 -NoProfile -File ..\test-vega-isolated.ps1 -SystemDebug
# Un solo banco nuevo: $env:VEGA_ONLY='streaming' (o 'compute', 'partial'); vaciar la variable para el conjunto completo.
# 3. Forza (instala, inicia, vigila y revierte). Usar un número de intento nuevo (siguiente: 20)
$h=(Get-FileHash bld\d3d12.dll).Hash
& $pwsh7 -NoProfile -File ..\test-forza-vega.ps1 -Hash $h -Attempt 20 -Seconds 3400
# 4. Detener la prueba en curso (el helper revierte y archiva el log en outputs\)
'Detener la prueba. Motivo observado: ...' | Set-Content ..\forza-vega-mosaicos-20.stop -Encoding utf8
# 5. Verificar la reversión y las protecciones
Test-Path 'C:\XboxGames\Forza Horizon 6\Content\d3d12.dll'
Get-ItemPropertyValue 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy' VerifiedAndReputablePolicyState
Get-MpComputerStatus | Select RealTimeProtectionEnabled,IsTamperProtected
```

Regenerar la tabla de cobertura tras agregar patrones a `vega/patterns-8-19.txt` (bash de MSYS2 o Git):

```bash
awk '/^Pattern/{ for(i=2;i<=NF;i++){split($i,kv,"="); v[kv[1]]=kv[2]} split(v["sync"],s,"/"); split(v["access"],a,"/"); split(v["layout"],l,"/"); printf "{%s,%s,0x%s,0x%s,0x%s,0x%s,0x%s,%s,%s,%s},\n", v["type"],v["queue"],s[1],s[2],a[1],a[2],v["flags"],v["placed"],l[1],l[2] }' vega/patterns-8-19.txt > vega/patterns-8-19.inc
```

Después, ajustar los recuentos esperados en los `static_assert` de `pattern_coverage.cpp`.

Copias de los scripts en el repositorio: `work/fz6-proxy-vega/scripts/`. Las versiones que se ejecutan están en `work/`. Durante una prueba, el log vivo del proxy es `%TEMP%\fz6-vega-<PID>.log`; buscar `rejected` para ver el primer fallo. En pantalla: el foco vuelve a la app de Claude entre acciones, así que hay que hacer clic en el juego antes de cada tecla.

## Archivo de revisiones anteriores (Codex)

| Revisión | Resultado |
|---|---|
| Base conservadora | FHE01 antes del menú (CreateReservedResource2 rechazado). Fuente en `outputs/fz6-vega-fuente.zip`. |
| 1–4 | Recursos reservados y colocados nativos, intro de Turn 10, carga negra por descartes. Las reconstrucciones están en `outputs/compilaciones/0N-reconstruida` y la rama `vega/historial-archivado`. |
| 5 `3c77db3` | Bloqueada por SAC (banco nativo). |
| 6 `6ce138f` (`463831FF…`) | Intento 7: **menú principal visual**; FHE01 al pedir Ajustes por `CreatePlacedResource2` UNDEFINED. |

## Restricciones vigentes

Defender, firewall y antitrampas activos; no eludir el antitrampas. Sin controladores modificados, sin falsear capacidades ni tocar archivos del sistema o WindowsApps. Emitir trabajo GPU real o devolver el error. SAC solo lo cambia el usuario, a mano y de forma temporal, y se reactiva al cerrar la sesión. Todo queda local: no publicar en GitHub ni en Internet.

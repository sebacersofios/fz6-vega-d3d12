# Informe técnico: intento 16, sincronización entre colas y streaming de texturas reservadas

6 de diciembre de 2026, Claude Code. No se compiló ni se ejecutó Forza después del intento 16. Base: rev. 7k (`7abe411`, DLL `441DF89D…D2A51`).

## 1. Resumen

- El intento 16 (rev. 7k) **superó los dos bloqueos anteriores**: 24 texturas MSAA seguidas y 0 rechazos por estado desconocido. Llegó más lejos en la carga del mundo: 120 s hasta el rechazo, contra 107 s en el intento 15, y 1802 líneas de log contra 1344.
- Nuevo bloqueo: la **primera subida por la cola de copia** de una textura de *streaming* recién creada. Es una textura reservada BC7 (formato 98, 9 mips, `flags=0`), creada con layout `SHADER_RESOURCE`. Sobre ella llega una barrera `UNDEFINED→COMMON` en la cola de **copia**, para los mips 1–8, con `SyncBefore=NONE`, `AccessBefore=NO_ACCESS`, `SyncAfter=COPY` y `AccessAfter=COPY_DEST`. El proxy la rechaza, `Close()` devuelve `E_NOTIMPL` en el hilo de streaming y el juego muestra **FHE01 `90b09b6f`**.
- **Sí existe un equivalente legado legítimo.** Es el patrón documentado de subida por cola de copia: recurso en `COMMON`, promoción implícita y decaimiento a `COMMON` al terminar cada `ExecuteCommandLists`. Para que también sea legal subir un mip mientras otra cola lee los demás, la textura necesita `ALLOW_SIMULTANEOUS_ACCESS`. Se comprobó que el runtime y el controlador de la Vega crean texturas reservadas BC7 y BC1 con ese flag en `COMMON` (`S_OK`).
- **Clasificación:** es un problema del **modelo de estados entre colas**, o sea, de seguimiento y traducción. No es de aliasing ni una limitación del controlador.
- **Próxima revisión propuesta: 7l**, "texturas de streaming", para el **intento 17**.

## 2. Qué pasó exactamente (log `outputs/d3d12-vega-mosaicos-16.log`)

```
10291843 tid=25980 CreateReservedResource2 native sparse resource dim=3 format=98 layout=6 legacy=192 flags=0
10291843 tid=25980 Pattern type=1 queue=3 sync=0/200 access=80000000/400 layout=-1/0 flags=0 placed=1
10291843 tid=25980 Barrier rejected group=0 entry=0: unsupported texture layout, queue or access
10291843 tid=25980 Rejected texture queue=3 format=98 resource-flags=0 ... layout=-1/0 flags=0 range=1,8,0,1,0,1
10291843 tid=25980   creation #3242 of 3243 api=CreateReservedResource2 format=98 flags=0 samples=1 state=192 ...
10291859 tid=8364  Close rejected: command list contains an unsupported barrier (x2)
```

- La textura se creó en el mismo milisegundo y en el mismo hilo que la barrera: es su primer uso.
- Las 21 texturas reservadas del intento 16 tienen el mismo perfil: `flags=0`, layout inicial `SHADER_RESOURCE` (6), estado legado 192 (`PIXEL|NON_PIXEL_SHADER_RESOURCE`), formatos BC1 (71/72), BC4 (80), BC5 (84), BC7 (98/99), además de 28 (RGBA8) y 34 (R16G16_FLOAT). Son el sistema de streaming de texturas.
- La contraparte en la cola directa ya aparecía en logs anteriores: `COMMON→SHADER_RESOURCE` y `COMMON→COPY_SOURCE` con `SyncBefore=NONE` y `AccessBefore=NO_ACCESS`, que es la "adquisición" tras la subida. El ciclo completo es: copia (subida) → cerca del juego → directa (lectura).

## 3. Por qué el traductor la rechaza (`vega/barriers.hpp`, `texture()`)

1. La rama de **activación** (`UNDEFINED→X`) exige tres cosas a la vez: cola `DIRECT`, rango completo y `LayoutAfter≠COMMON`. Esta barrera no cumple ninguna: es cola de copia, rango de mips 1–8 y `LayoutAfter=COMMON`.
2. Cae en la ruta genérica. `layout_state(UNDEFINED)` devuelve `false`, porque UNDEFINED no tiene estado legado, y se produce `"unsupported texture layout, queue or access"`.
3. Aunque se aceptara, la traducción directa sería ilegal. Su estado legado es `SHADER_RESOURCE`, explícito desde la creación, y **las colas de copia legadas solo aceptan recursos en `COMMON`**. La transición `SR→COMMON` tampoco se puede emitir en una cola de copia. Por eso no hay una traducción 1:1 dentro de la misma lista.

## 4. Qué dicen las especificaciones (consultadas hoy)

Fuentes: *D3D12 Enhanced Barriers* (DirectX-Specs) y *Using Resource Barriers to Synchronize Resource States* (Microsoft Learn).

- **Barreras mejoradas, colas de copia:** el único layout compatible es `COMMON`, y "no admiten transiciones de layout". Accesos admitidos: `COPY_SOURCE` y `COPY_DEST`. Sync admitido: `ALL`, `COPY` y `SPLIT`. `LAYOUT_COMMON` es legible en cualquier cola y escribible como destino de copia en cualquier cola. La barrera del juego, `UNDEFINED→COMMON`, expresa "descartá el contenido de esos mips y dejalos en COMMON".
- **Barreras mejoradas, `SYNC_NONE` como SyncBefore:** el subrecurso no se accedió antes en el mismo `ExecuteCommandLists`. Va con `NO_ACCESS`. Es el caso de "primera operación de la lista".
- **Barreras mejoradas, dependencias con colas de copia:** requieren `ACCESS_GLOBAL` o cercas. La coherencia directa↔cómputo está garantizada; la de copia no.
- **Legado, colas de copia:** "los subrecursos usados en colas de copia DEBEN estar en COMMON". La propia documentación recomienda evitar transiciones a `COMMON` salvo cuando el próximo acceso es en una cola de copia.
- **Legado, promoción implícita:** una textura no simultánea en `COMMON` puede promoverse en el primer acceso solo a `PIXEL_SR`, `NON_PIXEL_SR`, `COPY_SOURCE` y `COPY_DEST`. Las de acceso simultáneo pueden promoverse a cualquier estado salvo profundidad.
- **Legado, decaimiento a `COMMON` al terminar `ExecuteCommandLists`:** decaen (a) los recursos usados en una cola de copia, (b) los búferes, (c) las texturas con `ALLOW_SIMULTANEOUS_ACCESS` (aunque se hayan transicionado explícitamente) y (d) cualquier recurso promovido implícitamente a un estado de solo lectura. **No decae** una textura normal transicionada explícitamente a lectura en la cola directa, como hoy la 7k.
- **Legado, después de una promoción:** "actúa como una barrera implícita" y los accesos siguientes requieren barreras explícitas desde el estado promovido.
- **Acceso simultáneo:** permite que varias colas accedan a la vez a la textura (un escritor y lectores de otras regiones). Sin el flag, una textura no simultánea no debería escribirse en una cola mientras otra la lee.
- **Proyecto similar (Godot, `drivers/d3d12/rendering_device_driver_d3d12.cpp`):** en la ruta legada sigue el estado **por subrecurso** (`subresource_states`) y usa ese estado como `StateBefore`. Es el mismo enfoque que adoptó la 7k. Crea las texturas en `COMMON` "para interoperar con barreras legadas" y no modela la promoción ni el decaimiento. En la ruta mejorada, las colas de copia solo usan `COMMON` o `UNDEFINED`. Valida la estrategia de la 7k y la de mantener en `COMMON` las texturas que cruzan colas.

## 5. ¿Seguimiento, aliasing o controlador?

| Hipótesis | Veredicto | Motivo |
|---|---|---|
| Limitación del controlador | **No** | La Vega tiene `TiledResourcesTier 3`, colas de copia y BC7. Se comprobó que `CreateReservedResource` BC7 y BC1, con o sin `ALLOW_SIMULTANEOUS_ACCESS`, en `COMMON`, devuelve `S_OK` (`scripts/ReservedProbe.cs`). No hubo `DeviceRemoved` en ningún intento. |
| Aliasing | **No** | No interviene ninguna barrera de aliasing. El `UNDEFINED` significa "contenido nuevo de mips recién mapeados", no reutilización de memoria de otro recurso. |
| Seguimiento o modelo de estados | **Sí** | El proxy deja la textura en un estado legado explícito no `COMMON` (SR desde la creación) que nunca decae, y no tiene traducción para colas distintas de la directa. Es una diferencia de modelo: las barreras mejoradas separan layout y cola, y el legado ata el uso en copia a `COMMON`. |

## 6. ¿Qué indica el cambio de FHC00 a FHE01?

- **FHC00** ("Errores de tarjeta de video"): contexto `498592 \ 1002 \ 1638`, o sea build del juego, vendor y device PCI de la Vega. Apareció cuando el rechazo envenenaba la cola **de render**: falla `Signal` o `ExecuteCommandLists` y el juego lo trata como fallo del dispositivo gráfico.
- **FHE01** ("Error del juego"): contexto `498592 \ <hash de 32 bits>`. Apareció en el intento 9 (`dfccd978`, menú de Ajustes) y en el 16 (`90b09b6f`). El hash identifica el sitio del código que detectó el fallo, no un tipo de error gráfico. En el intento 16 es el `HRESULT` de `Close()` en el hilo de **streaming** (tid 8364), antes de llegar a la cola de render.
- **Conclusión:** el cambio de código indica **qué subsistema** del juego vio el rechazo del proxy (streaming en vez de render). No indica un fallo nuevo del hardware ni de la GPU. Es información útil: el bloqueo ya está en el sistema de streaming del mundo, no en el render.

## 7. Análisis de todos los patrones registrados (intentos 8–16)

185 patrones distintos de barreras mejoradas: 154 de textura, 30 de búfer y 1 global.

| Categoría (textura) | Cola | Rango | Patrones | Estado en la 7k |
|---|---|---|---|---|
| Activación `UNDEFINED→X` | directa | completo | 16 (13 seguidas) | traducida (RT/DS con `DiscardResource`, MSAA incluido) |
| Activación `UNDEFINED→COMMON` | **copia** | **parcial** | **1** | **sin traducción: bloqueo actual** |
| Desactivación `X→UNDEFINED` | directa | completo | 12 | traducida |
| Mismo layout con escritura | directa | completo | 11 | traducida (UAV nula o aliasing nulo) |
| Transición normal | directa | completo | 92 | traducida |
| Transición normal | directa | **parcial** (por mip) | 22 | traducida; desde la 7k se sigue por subrecurso |

- **Colas:** de los 185 patrones, **184 son de la cola directa** y 1 de la cola de copia. **No hubo ninguno en la cola de cómputo.** Los 30 de búfer y el único global también son de la directa.
- **Layouts usados:** COMMON, RENDER_TARGET, UNORDERED_ACCESS, DEPTH_STENCIL_WRITE/READ, SHADER_RESOURCE, COPY_SOURCE, COPY_DEST, RESOLVE_SOURCE/DEST y UNDEFINED. Los más frecuentes: `3↔6` (UAV↔SR) y `2↔6` (RT↔SR). Todos tienen mapeo legado salvo UNDEFINED, que se trata aparte.
- **Artefacto:** los 5 patrones `layout=-1/-1` aparecen solo en el intento 8. Son un error del registro de entonces (el `-1` de `LayoutBefore` pisaba `LayoutAfter`), ya corregido. No son barreras reales `UNDEFINED→UNDEFINED`.
- **Historial de rechazos** (primer rechazo de cada intento): DISCARD sin traducción (2–6, 11–14; resuelto en 7b y luego 7j con MSAA); alias en el mismo lote (4); global no UAV (8, resuelto en 7c); `SR→UNDEFINED` con `SyncAfter=ALL` (9, resuelto en 7d); `COPY_DEST→COPY_DEST` (10, resuelto en 7f); estado desconocido tras transiciones parciales (15, resuelto en 7k); copia `UNDEFINED→COMMON` (16, pendiente).
- **Creaciones rechazadas en todo el historial:** solo dos, de intentos tempranos: `CreatePlacedResource2 layout=-1` y "heap aliasing has not been implemented". Las dos se resolvieron en revisiones posteriores. En los intentos 12–16 no hubo ninguna. `castable-formats` siempre fue 0.

## 8. Sincronización entre colas: diseño propuesto

### Opciones evaluadas

| Opción | Idea | Ventajas | Problemas | Veredicto |
|---|---|---|---|---|
| A. Traducir 1:1 en la cola de copia | Emitir `SR→COMMON` en la lista de copia | Simple | **Ilegal** en el modelo legado | Descartada |
| B. Corrección en otra cola | Antes de la lista de copia, una lista del proxy en una cola directa propia transiciona a `COMMON`, señala una cerca y la cola de copia la espera | No cambia la creación del recurso | Hay que replicar las `Wait` de la cola de copia (gancho a `ID3D12CommandQueue::Wait`) para no adelantarse a las lecturas del juego. Riesgo de interbloqueo si se usara la cola directa del juego. No resuelve el acceso concurrente a distintos mips entre colas | Alternativa de reserva |
| C. Ignorar la barrera ("no-op") con la textura en SR | — | — | Copia sobre un recurso en un estado no `COMMON`: viola las reglas legadas, sería falsear | Descartada |
| **D. Texturas de streaming en `COMMON` con acceso simultáneo** | Las reservadas de solo lectura se crean con `ALLOW_SIMULTANEOUS_ACCESS` y estado legado `COMMON`. Se usan por promoción implícita y decaen a `COMMON` al final de cada `ExecuteCommandLists` | Es el patrón legado documentado para subidas por copia. Permite subir un mip mientras otra cola lee los demás. No necesita colas ni cercas del proxy. Las cercas del juego ordenan las colas, y el decaimiento garantiza la visibilidad tras la cerca | Cambia los flags de creación (`GetDesc` los muestra). El acceso simultáneo desactiva la compresión, irrelevante en BC. Las escrituras y lecturas en la misma `ExecuteCommandLists` requieren barreras explícitas desde el estado promovido | **Recomendada** |

### Reglas de la opción D (rev. 7l)

**Clase "textura de streaming":**
- creada con `CreateReservedResource2`;
- `TEXTURE2D` (incluye arrays) con 1 muestra;
- sin `ALLOW_RENDER_TARGET`, `ALLOW_DEPTH_STENCIL` ni `ALLOW_UNORDERED_ACCESS` (`flags & 0x7 == 0`) y sin `DENY_SHADER_RESOURCE`;
- layout inicial de solo lectura (`SHADER_RESOURCE`, `COMMON`, `GENERIC_READ`, `COPY_SOURCE`) o `UNDEFINED`.

Se crea con `CreateReservedResource1(flags | ALLOW_SIMULTANEOUS_ACCESS, COMMON)`, se marca con un nuevo `marker_streaming` y queda **fuera** del seguimiento de alias: su estado al empezar cada `ExecuteCommandLists` siempre es `COMMON`.

Traducción de barreras sobre texturas de streaming, en cualquier cola y con cualquier rango:

| Caso | Condición | Legado emitido | Justificación |
|---|---|---|---|
| S1 | `LayoutBefore=UNDEFINED`, `AccessBefore=NO_ACCESS` y `LayoutAfter` compatible con la cola (copia: solo `COMMON`) | nada | Contenido descartable. El estado ya es `COMMON` y el primer acceso promueve. DISCARD no hace falta (no es RT ni DS). |
| S2 | `SyncBefore=NONE`, `AccessBefore=NO_ACCESS` (adquisición al inicio de la `ExecuteCommandLists`) | nada | Por el decaimiento, el estado es `COMMON`. Las lecturas promueven a SR o `COPY_SOURCE`, y en las simultáneas a cualquier estado. |
| S3 | Mismo layout con escritura antes y después (copia tras copia) | aliasing `(null,null)` | Dependencia WAW. Mismo mecanismo validado en la 7f en las tres colas. |
| S4 | `AccessBefore=COPY_DEST`, con SyncBefore ≠ NONE, hacia acceso de lectura en la misma `ExecuteCommandLists` | transición `COPY_DEST→estado de lectura` en el rango pedido | Después de una promoción a escritura hace falta una barrera explícita. En la 7k el mapeo de lecturas ya existe. |
| S5 | Cualquier otro caso (lectura→escritura en la misma `ExecuteCommandLists`, UAV, RT) | **rechazo con registro detallado** | El estado promovido exacto no es determinable. No se adivina. |

### Seguridad de la sincronización

- **Entre colas:** el orden lo dan las cercas del propio juego (`Signal`/`Wait`). Ya son obligatorias con barreras mejoradas, porque las barreras no sincronizan entre colas. El proxy no agrega ni quita cercas.
- **Visibilidad:** al terminar la `ExecuteCommandLists` de copia, el recurso decae a `COMMON` y sus escrituras quedan visibles para la otra cola tras la cerca. Es el contrato legado documentado.
- **Concurrencia por subrecurso** (subir el mip 0 mientras se leen los mips 1–8): es legal solo con `ALLOW_SIMULTANEOUS_ACCESS`. Por eso la opción D lo incluye.

## 9. Incompatibilidades pendientes y previstas

| # | Incompatibilidad | Estado | Probabilidad durante la carga del mundo | Solución propuesta |
|---|---|---|---|---|
| 1 | Subida por cola de copia a textura reservada (`UNDEFINED→COMMON`, rango parcial) | **bloqueo actual** | segura | 7l, opción D |
| 2 | Otras barreras de copia sobre texturas de streaming (`COMMON→COMMON` con escritura, varias regiones) | previsto | alta | 7l, reglas S1–S3 |
| 3 | Barrera **global** en la cola de copia (hoy se rechaza) | previsto | media | aliasing `(null,null)`, ya validado en la cola de copia en la 7f; banco aparte |
| 4 | Barreras de **búfer** en la cola de copia (búferes de subida) | previsto | media | los búferes decaen siempre; `COPY_DEST→COPY_DEST` ya se traduce en las tres colas |
| 5 | Texturas de streaming con UAV o RT (p. ej. generación de mips por cómputo) | posible | baja-media | fuera de la clase D; requeriría la opción B o seguimiento con decaimiento |
| 6 | Activación `UNDEFINED→X` en la cola de **cómputo** (cómputo asíncrono) | posible | media | extender la activación a `COMPUTE` con el seguimiento por subrecurso de la 7k (sin `DiscardResource`, que es exclusivo de directa y cómputo en RT/DS) |
| 7 | Activación `UNDEFINED→X` con **rango parcial** en la cola directa | posible | media | ya es viable con la 7k: transiciones por subrecurso y `DiscardResource` con región |
| 8 | Barreras **split** (`SYNC_SPLIT`) | posible | baja | mapear a `BEGIN_ONLY` y `END_ONLY` legados; la 7k ya marca `split` en el seguimiento |
| 9 | Texturas comprometidas o colocadas con `ALLOW_SIMULTANEOUS_ACCESS` en barreras mejoradas (hoy `describe_resource` las rechaza) | posible | baja | tratarlas con las reglas de decaimiento (clase D generalizada) |
| 10 | Memoria: presupuesto local 12,2 GB compartido y 0,5 GB dedicado | riesgo | media | observar `QueryVideoMemoryInfo` y fallos de `MakeResident` o creación (E_OUTOFMEMORY) |
| 11 | Rendimiento o TDR de la Vega 8 en el mundo | riesgo | desconocida | medir recién cuando cargue; 720p y preajuste mínimo |
| 12 | Funciones sin soporte nativo (Mesh Shaders tier 0, sin DXR, Sampler Feedback) | riesgo | baja | el juego ya eligió rutas alternativas hasta aquí; no se falsean capacidades |

## 10. Plan técnico del intento 17 (rev. 7l), en orden

1. **Diagnóstico ampliado**, sin cambio de comportamiento:
   - en un rechazo, seguir traduciendo el resto del grupo y de la llamada en modo "solo registro", para listar **todas** las barreras sin traducción de ese momento, no solo la primera;
   - agregar a cada patrón nuevo la clase de recurso (colocado, comprometido, reservado o streaming), los flags y el formato.
2. **Texturas de streaming (opción D):**
   - en `reserved()`, clasificar, crear con `ALLOW_SIMULTANEOUS_ACCESS` y `COMMON`, y marcar con `marker_streaming`;
   - en `Shape`, agregar `streaming`; `describe_resource` lo completa y acepta esas texturas aunque tengan acceso simultáneo;
   - en `texture()` (barriers.hpp), agregar una rama al principio con las reglas S1–S5, válida en las tres colas;
   - comprobaciones `constexpr` en `compile_checks.cpp` para S1–S5 y para el rechazo de los casos no admitidos.
3. **Global y búfer en la cola de copia** (ítems 3 y 4): solo si el diagnóstico del paso 1 los muestra; si no, quedan preparados con banco pero desactivados.
4. **Bancos nuevos** (antes de tocar Forza), con Agility 619 y con la capa de depuración del sistema; si se puede, también validación por GPU (`ID3D12Debug1::SetEnableGPUBasedValidation`):
   - `RunStreaming`: textura reservada BC7 256×256 con 9 mips, creada por `CreateReservedResource2` con layout SR a través del proxy; `UpdateTileMappings` de todos los tiles a un heap. En la cola de copia: barrera `UNDEFINED→COMMON` de los mips 1–8 (el patrón exacto del juego), `CopyTextureRegion` desde un búfer de subida y `Signal`. En la cola directa: `Wait`, adquisición `COMMON→SR` con `SyncBefore=NONE`, adquisición `COMMON→COPY_SOURCE`, copia a lectura y comparación de bytes.
   - Segunda ronda: subir el mip 0 por copia mientras la directa lee los mips 1–8 (concurrencia con acceso simultáneo).
   - Debe **fallar con la 7k** (reproducir el `E_NOTIMPL` de `Close`) y pasar con la 7l, sin mensajes de la capa de depuración.
5. **Regresión:** los 21 bancos actuales (MSAA, subrecursos, copias y alias) siguen en PASS.
6. **Intento 17**, con autorización del usuario y SAC según su decisión: `-Attempt 17 -Seconds 3400`, título → Entrar → Continuar. Si carga el mundo, conducir con el teclado y registrar los FPS aproximados.
7. **Siguientes revisiones**, según lo que muestre el diagnóstico del paso 1: cómputo (ítem 6), activación parcial (7), split (8) y luego rendimiento.

**Criterios para no falsear:** ninguna barrera se omite sin una regla legada documentada (promoción, decaimiento o barrera nula superconjunto). Lo que no tiene equivalente se rechaza con registro. No se tocan las capacidades que informa el dispositivo.

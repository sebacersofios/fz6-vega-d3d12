Adaptación experimental para Radeon Vega 1002:1638

Base revisada
IMXNOOBX/fz6-proxy, release-1, commit 47b4d5a6d0bf9630b7863634c0a238b712064fbb
https://github.com/IMXNOOBX/fz6-proxy/tree/47b4d5a6d0bf9630b7863634c0a238b712064fbb
La tabla de exportaciones se conserva de ese proyecto. Los stubs se portaron
a sintaxis GNU para usar el compilador UCRT64 ya instalado.

Compilación
Ejecutar build-vega.ps1 con MSYS2 UCRT64 y un compilador GCC x64 con C++20.
El script comprueba las posiciones COM y casos de traducción en compilación.
Genera bld/d3d12.dll y el banco bld/vega-probe.exe o bld/vega-probe.dll.
La compilación no instala archivos.

Comportamiento
Se conserva el resultado nativo de CheckFeatureSupport, incluido Shader
Model 6.7, MeshShaderTier y EnhancedBarriersSupported. La traducción parcial
no activa el indicador de Enhanced Barriers. Se registra la creación por
el export tradicional y por la fábrica Agility, y la memoria se consulta
en IDXGIAdapter3 sin modificar los resultados. El registro se escribe como
fz6-vega-<PID>.log en la carpeta temporal del proceso.

La traducción admite transiciones comprobables de texturas, accesos
explícitos de búfer y sincronización global equivalente a una barrera UAV.
CreateReservedResource2 y CreatePlacedResource2 usan la creación nativa
clásica, con el mapeo de mosaicos, el heap y las barreras de aliasing de D3D12.
La activación con descarte de una textura colocada de estado de lectura
conocido emite una barrera de aliasing y una copia GPU completa por
subrecurso de color. La revisión posterior agrega el descarte clásico de
profundidad y permite continuar con las transiciones siguientes del lote.
Sigue rechazando descartes de estado incierto, split, rangos parciales de
búfer o listas de formatos. La cola rechaza listas con traducciones fallidas
antes del envío. Las sesiones de recursos protegidos siguen la API nativa.

Prueba aislada y estado de esta compilación
El banco prueba la fábrica Agility 619 y compara las capacidades nativas
con las observadas a través de la adaptación. Incluye una copia de búfer,
una copia de textura con lectura de resultados, rechazo de una barrera,
rechazo de su lote y recuperación de la lista mediante Reset. También prueba
dos texturas mapeadas al mismo mosaico físico, dos texturas colocadas en el
mismo offset y la inicialización por descarte con lectura en la CPU.
Uso previsto en un entorno que autorice los binarios mediante su política
vigente: vega-probe.exe <ruta absoluta a d3d12.dll> <directorio de Agility 619>
La ruta de Agility debe terminar en barra invertida.

El banco validó ambas formas de aliasing y el descarte R11G11B10_FLOAT con
Control inteligente de aplicaciones activo. Forza reprodujo la introducción
con esa versión. La revisión posterior con profundidad compiló, pero la
política de Windows bloqueó la DLL del banco antes de que pudiera probarse.
Los resultados están en outputs/prueba-vega-mosaicos-*.txt y
outputs/d3d12-vega-mosaicos-*.log.

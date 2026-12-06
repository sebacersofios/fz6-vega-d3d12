# Por qué Smart App Control bloquea la 7o y permite la 7n

Investigado el 6-dic-2026, con Smart App Control activo. Evidencia en
`outputs/sesion-juego-20261206/codeintegrity-hoy.txt`.

## Hechos

- **La 7o se bloquea en cualquier carpeta**: `bld\`, el archivo de compilaciones y el paquete.
  - Code Integrity registra el par de eventos **3033 + 3077**: bloqueo aplicado por la política `VerifiedAndReputableDesktop` (`{0283ac0f-…}`).
  - Nivel de firma pedido 2, validado 1 (sin firma), estado `0xc0e90002`.
  - El hash plano (`DF12B86D…DED7`) coincide con el SHA-256 de la DLL.
  - `LoadLibrary` devuelve el error 4551 (0x800711C7).
- **La 7n carga** con la misma política y no genera eventos de bloqueo.
- **Las dos DLL son equivalentes para Windows:**
  - mismo compilador y opciones;
  - ninguna tiene firma Authenticode ni recurso de versión;
  - tamaños de 710 867 y 712 981 bytes;
  - Defender (`MpCmdRun -Scan -ScanType 3`) no encuentra amenazas en ninguna.
- **Historial por hash, con el mismo tipo de binario:**

| Resultado | Hashes |
|---|---|
| Permitidas | 7b `0605…`, 7c `B40E…`, 7d `005E…`, 7f `8767…`, 7l `EB81…`, 7m `9A1F…`, 7n `3083…` |
| Bloqueadas | 7 original `7A38…`, 7e `8D18…`, 7g `544A…`, 7k archivada `441D…`, 7o `DF12…` |

  No hay relación entre el contenido del cambio y el resultado.
- En bloqueos anteriores, los eventos 3077 mostraban `DefenderMadeCloudCall=true`, sin amenaza y sin confianza devuelta.

## Explicación

Smart App Control solo permite código que cumple una de dos condiciones:
1. está firmado con un certificado de una autoridad del programa de raíces de Microsoft;
2. el servicio en la nube de Microsoft predice que es seguro.

Las DLL del parche no tienen firma, así que **cada compilación depende de una predicción de la nube
para su hash exacto**. La 7n recibió una predicción favorable y la 7o no. Desde fuera no se puede
saber por qué: no es una detección de malware, y no depende de la carpeta ni del contenido
funcional. Además, Smart App Control **no tiene excepciones por archivo ni lista de permitidos**:
solo se puede desactivar por completo.

## Soluciones legítimas con las protecciones activas

| Opción | ¿Funciona con SAC activo? | Costo / requisitos | Decisión |
|---|---|---|---|
| **Usar la 7n**, que hoy está permitida | Sí | Ninguno | **Vigente.** El instalador y `Comprobar.cmd` repiten la prueba de carga, porque la reputación de un hash podría cambiar. |
| Firmar la DLL con un certificado de firma de código de una CA pública (OV) | Sí: es el camino que Microsoft indica | Pago anual, validación de identidad y token de hardware. Trusted Signing (Azure) para personas físicas solo está disponible en EE. UU. y Canadá. | No se hace: el usuario indicó no buscar certificados pagos. Queda documentado como la única vía para que cualquier revisión nueva cargue sin depender de la predicción. |
| Recompilar hasta que un hash pase | A veces | — | **Descartada:** es manipular al clasificador, y el usuario lo prohibió. |
| Certificado autofirmado o de prueba | No: SAC no lo acepta | — | Descartada. |
| Política suplementaria de WDAC o excepción | No existe con SAC | Modifica protecciones | Descartada. |
| Desactivar SAC temporalmente | Sí | Baja la protección | Solo por decisión manual del usuario, y solo para mediciones (ya se hizo para los bancos de la 7o). |
| Enviar el archivo a Microsoft para su análisis | No hay documentación de que cambie la decisión de SAC | Sube la DLL a Microsoft | No se hizo, porque el usuario pidió no publicar nada. Queda como opción que decide el usuario. |

**Conclusión:** con las protecciones activas y sin pagar un certificado, no hay una forma legítima
de que la 7o cargue. La 7n queda como revisión de uso diario. Su única desventaja frente a la 7o es
el registro detallado, cuyo costo estimado es bajo (ver `ANALISIS.md` de la sesión). Si en el
futuro hace falta otra revisión, la firma con un certificado de CA pública es el único camino
estable.

## Fuentes

- Microsoft Q&A: [Smart App Control blocks locally compiled .NET DLLs (0x800711C7)](https://learn.microsoft.com/en-us/answers/questions/6086325/smart-app-control-blocks-locally-compiled-net-dlls)
- Microsoft Q&A: [Supported way to run a locally built application with Smart App Control enabled](https://learn.microsoft.com/en-us/answers/questions/6039272/supported-way-to-run-a-locally-built-application-w)
- Microsoft Q&A: [Trusted Signing: validly signed installer blocked by Smart App Control (Error 4551)](https://learn.microsoft.com/en-us/answers/questions/6086348/trusted-signing-validly-signed-installer-blocked-b)
- Microsoft Q&A: [How to safely test unsigned applications without commercial code signing](https://learn.microsoft.com/en-ie/answers/questions/6033458/windows-11-smart-app-control-how-to-safely-test-un)

Son hilos de foros de Microsoft, no documentación oficial. Coinciden en lo esencial: no hay
excepciones por archivo; para código sin firma, decide la predicción de la nube; y los
certificados autofirmados no sirven.

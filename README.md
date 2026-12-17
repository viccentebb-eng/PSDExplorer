# PSD Explorer 1.3.0

Extensión de Windows Explorer para miniaturas y vista previa de archivos Adobe Photoshop **PSD / PSB** y fotos RAW de cámara (**ARW, NEF, CR2, DNG**).

## Novedades de 1.3.0

- **Fotos RAW: ARW, NEF, CR2 y DNG.** Se muestra el JPEG que la cámara guarda dentro del archivo, derecho según su orientación. No se revela el sensor, así que es inmediato.
- El instalador avisa cuando falta actualizar.

## Novedades de 1.2.1

- **Actualizar ya no deja cargada la DLL vieja.** El instalador y "Reiniciar Explorer" ahora cierran los procesos de vista previa (prevhost) y de miniaturas (dllhost) que tengan la DLL anterior; Windows abre otros con la nueva. Antes la vista previa seguía borrosa hasta cerrar sesión.

## Novedades de 1.2.0

- **Miniaturas nítidas.** Photoshop guarda una vista previa de ~160 px dentro del archivo; antes se usaba siempre y Explorer la estiraba. Ahora solo se usa si alcanza el tamaño pedido; si no, se decodifica la imagen completa, reduciéndola por promedio de área.
- **Composites ZIP y ZIP con predicción** (8 y 16 bits): ya no se queda el icono de Photoshop en esos archivos.
- **Actualizar ya no se atora.** Cada build se instala en su propia carpeta (`versión-huella`), así que el error *"La DLL instalada no coincide con la versión nueva"* desaparece; no hay que cerrar el Explorador para actualizar.
- **Interfaz nueva**: menú lateral, tarjetas, botones planos, escala con tu DPI e icono propio.
- Límite de tiempo y de memoria por archivo para que un PSD enorme o dañado no cuelgue el Explorador.

El detalle completo está en `CHANGES.txt`.

## Compilar en Windows

Requisitos:

- Windows 10/11 x64.
- Visual Studio/Build Tools con **Desktop development with C++**.
- Windows SDK.
- CMake disponible en PATH.

Ejecuta:

```bat
BUILD_WINDOWS.cmd
```

Al terminar crea:

```text
PSDExplorer-1.3.0-win-x64.zip
```

## Flujo con GitHub (recomendado)

Clona el repositorio una sola vez. Después cada actualización se obtiene con:

```bat
UPDATE_AND_BUILD.cmd
```

Ese script ejecuta `git pull --ff-only` y después compila/prueba la versión actual. El repositorio también incluye `.github/workflows/windows-build.yml`, que compila en un runner Windows y deja un artefacto x64 en GitHub Actions.

## Instalación / reparación

Ejecuta `PSDExplorerSetup.exe` y usa **Instalar / Reparar**. Esta versión:

1. copia la DLL a `%LOCALAPPDATA%\PSDExplorer\<versión>-<huella>\`;
2. verifica que la copia sea idéntica;
3. registra los CLSID y asociaciones PSD/PSB y RAW (ARW, NEF, CR2, DNG);
4. intenta activar el proveedor COM de inmediato;
5. si falla, muestra el HRESULT en vez de reportar falsamente que todo está bien.

Después usa **Verificar integración** y **Reiniciar Explorer**.

## Diagnóstico de miniatura

En **Diagnóstico > Probar miniatura** se muestran tres resultados:

- **Activación COM**: Windows puede crear nuestro `IThumbnailProvider`.
- **Proveedor directo**: la DLL puede abrir y generar thumbnail del archivo elegido.
- **Explorer / caché**: el Shell puede obtener la miniatura a través de su ruta normal.

Esto separa problemas de registro, decoder y asociación/caché.

## Compatibilidad del decoder

- Preview JPEG incrustado PSD/PSB: sí.
- Composite RAW: sí.
- RLE / PackBits: sí para PSD y PSB.
- ZIP / ZIP Prediction: sí (decoder propio, sin dependencias).
- RAW de cámara basados en TIFF (ARW, NEF, CR2, DNG): sí, con el JPEG incrustado. CR3 lo resuelve Windows.
- Fallback: 8/16 bits; Gray, RGB y CMYK. Sin gestión de color (ICC) ni Lab / Indexado / Duotono todavía.

## Caché

Windows almacena las miniaturas en `%LOCALAPPDATA%\Microsoft\Windows\Explorer\thumbcache_*.db`. La app puede medir y limpiar esa caché, con la advertencia de que es global para Explorer.

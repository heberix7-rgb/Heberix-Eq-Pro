# HEBERIX EQ

Ecualizador paramétrico de 8 bandas en formato VST3 (C++17 + JUCE 8.0.8).

## Compilar

Necesitas CMake 3.22 o superior, Git y un compilador de C++17. CMake descarga JUCE 8.0.8 la
primera vez (requiere internet). Si ya lo tienes, añade `-DJUCE_DIR=/ruta/a/JUCE`.
Ejecuta los comandos dentro de la carpeta `heberix-eq`.

### Windows (Visual Studio 2022 con "Desarrollo para el escritorio con C++")

```bat
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Copia la carpeta `build\HeberixEQ_artefacts\Release\VST3\HEBERIX EQ.vst3` completa a
`C:\Program Files\Common Files\VST3\` (pide permisos de administrador).

### macOS (Xcode y sus herramientas de línea de comandos)

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cp -R "build/HeberixEQ_artefacts/Release/VST3/HEBERIX EQ.vst3" ~/Library/Audio/Plug-Ins/VST3/
```

Un binario compilado en otro equipo y sin firmar puede quedar bloqueado por Gatekeeper.
Para uso propio: `xattr -dr com.apple.quarantine "<ruta al .vst3>"` y, si hace falta,
`codesign --force --deep -s - "<ruta al .vst3>"`. Para distribuirlo hay que firmar y notarizar.

### Linux (Ubuntu/Debian)

```sh
sudo apt install build-essential cmake git libfreetype-dev libfontconfig1-dev libx11-dev \
     libxext-dev libgl-dev libxrandr-dev libxinerama-dev libxcursor-dev libasound2-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
xvfb-run -a ctest --test-dir build --output-on-failure   # sin xvfb-run si hay escritorio
mkdir -p ~/.vst3 && cp -R "build/HeberixEQ_artefacts/Release/VST3/HEBERIX EQ.vst3" ~/.vst3/
```

### Sin compilador propio: GitHub Actions

Sube esta carpeta como raíz de un repositorio de GitHub. `.github/workflows/build.yml` compila en
Windows y macOS y deja el VST3 descargable en la pestaña **Actions** (sección *Artifacts*).

## Cargarlo en el DAW

Instala el `.vst3`, abre el DAW, vuelve a escanear los plugins e inserta **HEBERIX EQ** (fabricante
Heberix, categoría EQ) en una pista de audio. FL Studio, Reaper, Ableton Live, Cubase y Studio One
admiten VST3; Logic Pro y Pro Tools no.

## Uso

| Acción | Resultado |
|---|---|
| Arrastrar un nodo | Horizontal: frecuencia. Vertical: ganancia (o Boost) |
| Rueda sobre un nodo | Q (o Cut) |
| Doble clic en nodo / mando / valor | Ganancia 0 / valor por defecto / escribir |
| Selector bajo cada banda | Estéreo, Mid, Side, Izquierda o Derecha |
| Fase Natural | Fase y magnitud del modelo analógico, con latencia |
| Analizador / Opciones | Espectro de entrada (gris) y salida (naranja): rango, referencia, respuesta, suavizado, inclinación |
| Guardar / Cargar | Presets propios `.heberix` (por defecto en Documentos/HEBERIX EQ Presets) |
| Render: GPU/CPU | Activa o desactiva OpenGL |

### Atajos (botón **Atajos** para verlos y cambiarlos)

`1`-`8` banda, `Tab` / `Shift+Tab` siguiente / anterior, `E` encender, flechas izquierda/derecha
frecuencia, arriba/abajo ganancia (con `Shift`, paso fino), `Z` / `X` Q o Cut, `T` tipo, `M` canal,
`B` bypass, `A` analizador, `P` Fase Natural, `Shift+R` plano, `H` ayuda.

Solo actúan cuando el plugin tiene el foco (haz clic en el fondo). No se capturan la barra espaciadora
ni combinaciones con Ctrl/Cmd/Alt. Algunos DAW se quedan las teclas: en FL Studio revisa que el
teclado musical esté desactivado.

## Diseño

### Filtros sin sobremuestreo
Cada filtro se define como un prototipo analógico `H(s)`. El filtro digital de 2.º orden se obtiene
ajustando por mínimos cuadrados su respuesta de potencia a la analógica entre 0 y Nyquist, partiendo
de la transformación bilineal, y se ejecuta como filtro de estado variable (estable al modular).

Error máximo medido de 20 Hz a `min(20 kHz, 0,45 fs)`, con filtros hasta 16 kHz, ±12 dB, Q 0,5 a 8
(shelves hasta Q 2):

| fs | Campana | Shelves | High/Low pass | Boost/Cut |
|---|---|---|---|---|
| 44,1 kHz | 0,47 dB | 0,49 dB | 1,6 dB | 0,01 dB |
| 48 kHz | 0,39 dB | 0,61 dB | 1,2 dB | 0,01 dB |
| 96 kHz | 0,19 dB | 0,15 dB | 0,4 dB | 0,01 dB |

**Fuera de ese rango el ajuste empeora.** Con filtros por encima de Nyquist (26-30 kHz a 44,1/48 kHz)
los shelves pueden desviarse varios dB y el **high-pass falla por completo** (más de 20 dB). Para
trabajar por encima de 20 kHz usa 96 kHz o más: a 44,1/48 kHz esas frecuencias no existen en el audio.

### Fase Natural
Un FIR corrige el cociente entre la respuesta analógica y la de los filtros digitales
(`H_analógico / H_digital`), diseñado por muestreo en frecuencia y enventanado. Latencia: 64 muestras a
44,1/48 kHz, 128 a 96 kHz y 256 a 192 kHz, declarada al host. En las pruebas (campanas de ±9 dB, 500 Hz a
14 kHz) el error de fase bajó de hasta 14° a 0,01°.

Límites: la precisión es menor cerca de Nyquist, con Q muy alta en graves o con filtros fuera de rango;
en bandas Mid/Side la corrección se promedia entre ambos (aproximada); activar o desactivar el modo
produce un fundido breve; durante automatizaciones la corrección se actualiza cada ~11 ms.

### Boost/Cut (inspirado en el EQP-1A)
Dos shelves de primer orden simultáneos: realce en la frecuencia elegida (20-200 Hz) y atenuación dos
octavas por encima. Al usar ambos queda realce en los subgraves y un hueco en los medios-graves.
Es un diseño propio inspirado en ese comportamiento: **no** modela los componentes, la válvula, los
transformadores ni sus curvas medidas.

### Analizador y gráficos
El hilo de audio copia la señal (suma mono) a colas sin bloqueos; la FFT de 8192 puntos se calcula en el
hilo de la interfaz. Con **Render: GPU** la interfaz se compone con OpenGL (`juce::OpenGLContext`); el
cálculo de las curvas y la rasterización de trazos siguen usando CPU. Si el contexto no se crea en unos
3 s se vuelve al dibujo por CPU. En macOS OpenGL está obsoleto pero disponible.

### Precisión y CPU
Todo el proceso interno es de 64 bits y admite búferes de 32 y 64 bits del host.

Motor solo (sin interfaz), estéreo, 8 campanas, bloques de 256, `-O3`, máquina virtual Linux x86_64 de
2 núcleos; porcentaje de un núcleo respecto al tiempo real (`build/Benchmark`):

| fs | Modo | Escenario | Media | Peor bloque |
|---|---|---|---|---|
| 48 kHz | sin latencia | 8 bandas estáticas | 0.32 % | 2.7 % |
| 48 kHz | Fase Natural | 8 bandas estáticas | 0.82 % | 5.5 % |
| 48 kHz | sin latencia | 8 bandas automatizadas | 3.17 % | 12.9 % |
| 48 kHz | Fase Natural | 8 bandas automatizadas | 4.81 % | 21.5 % |
| 96 kHz | sin latencia | 8 bandas estáticas | 0.64 % | 7.6 % |
| 96 kHz | Fase Natural | 8 bandas estáticas | 2.44 % | 22.9 % |
| 96 kHz | sin latencia | 8 bandas automatizadas | 5.24 % | 18.2 % |
| 96 kHz | Fase Natural | 8 bandas automatizadas | 10.29 % | 59.1 % |

Los "peores bloques" incluyen interrupciones de la máquina virtual. Mide en tu equipo.

## Otras limitaciones

- High-pass y low-pass solo de 12 dB/octava.
- Sin limitador: vigila el medidor (picos de muestra, no true-peak) y usa TRIM.
- Ganancia ±12 dB; Cut hasta 16 dB.
- La automatización se lee una vez por bloque.
- Solo mono o estéreo (en mono, Side y Derecha no actúan).
- Sin deshacer ni comparación A/B.

## Licencias

JUCE se distribuye bajo AGPLv3 o licencia comercial. Antes de distribuir el plugin, revisa las
condiciones en <https://juce.com/>. "VST" es una marca de Steinberg.

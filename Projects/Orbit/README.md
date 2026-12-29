# Orbit · Anima tu primer personaje en Zeal

Abre **Orbit.zeal** en ZealEditor y pulsa **Play** en la barra principal. Los dos robots corren al mismo ritmo. El de la izquierda saluda y sonríe cada cuatro segundos. El de la derecha sirve de referencia para comprobar que las piernas continúan en la misma fase.

Si tienes el editor en inglés, busca **Animation Studio**, **Save as copy** y **Actor clip overrides**. Puedes cambiar de idioma con **ES** en la barra inferior.

## Prueba los pulsadores de Acceso

En Proyecto, abre **Assets/Scenes/Acceso.zealscene**. Pulsa **Play** y observa la mano, los ojos y la boca. Esta escena usa una señal sintética con pausas. Contiene pulsos de volumen variable para probar la apertura de la mandíbula y su cierre en silencio.

1. Sal de Play y abre **Press.zealanim**. Activa **Referencia de escena** y ve al fotograma **18** para el botón superior o al **57** para el inferior. El rombo amarillo controla la mano. Arrastra los ejes o usa los campos XYZ. Prueba también la guía del codo.
2. Pulsa **Ventana independiente** para sacar el estudio. Puedes maximizarlo con la barra del sistema y regresar con **Volver al editor**. El botón derecho gira la cámara, la rueda acerca el personaje y **Encuadrar** recupera la vista inicial.
3. En **Dialogue.zealanim → Cara** prueba **Sonrisa nerviosa**. Combina el 80 % de preocupación y el 65 % de sonrisa. **Emotions.zealface** guarda la biblioteca y **Orbit.zealrig** incluye la mano, la cara y un mando para los dos brazos.
4. En **Voz** mira la apertura generada a partir de **Signal.wav**. Cambia el audio por una frase tuya y usa **Corrección** para retocar una pausa. **Guardar copia** crea una variante sin cambiar el ejemplo.
5. Abre **Access.zealgraph** para ver la mano en una capa y la cara en otra. La pose guardada solo contiene las rotaciones calculadas para la cadena IK. El archivo conserva también las pistas editables.

Con el estudio enfocado, **Espacio** reproduce o pausa, **Ctrl+Z** deshace, **Ctrl+Y** rehace, **Ctrl+S** guarda y **Ctrl+Mayús+S** guarda una copia.

## Cambia el saludo solo en Orbit 01

1. Sal de Play y selecciona **Orbit 01** en la jerarquía. En el panel Proyecto, haz doble clic en **Hello.zealanim**.
2. Pulsa **Reproducir** dentro del estudio. Detén la reproducción y selecciona un punto de la pista **Wave**. Arrástralo hacia abajo para reducir el gesto o hacia un lado para cambiar su ritmo. **Raise** controla la elevación del brazo.
3. Pulsa **Guardar copia** y escribe `SaludoCorto`. Zeal crea el recurso en `Assets/Animations`. **Guardar** actualizará esa copia en adelante. Si editas el original, todos los personajes que lo usen verán el cambio.
4. En el inspector del personaje abre **Animador → Clips de este personaje**. En **Greeting/Wave** elige la copia. Guarda la escena y vuelve a Play. Para restaurar el saludo inicial selecciona **Usar el grafo**.
5. Usa **Asignar al personaje** solo si quieres sustituir la animación completa del personaje. Al asignar un clip suelto se reemplaza el grafo y se eliminan sus sustituciones locales.

## Combina movimiento, gestos y expresiones

Abre **Orbit.zealgraph**, pulsa **Reproducir** en el estudio y prueba **Activar** junto a **Wave** y **Happy** por separado o juntos. Cambia la capa seleccionada para ver los estados y las flechas de cada transición.

| Capa | Qué controla | Cómo se activa |
| --- | --- | --- |
| Locomotion | El clip Run importado de Orbit.gltf | Baja Speed a 0 para detenerlo y súbelo a 1 para correr |
| Greeting | Arm.L y Forearm.L mediante la máscara de huesos | Wave reproduce Hello y vuelve a Rest |
| Smile | La expresión Joy de Smile.zealanim | Happy reproduce la sonrisa y vuelve a Rest |

El primer estado de cada capa es el inicial. Las transiciones se evalúan en orden. Los nombres de capa y estado identifican las sustituciones de cada personaje. Si cambias un nombre, revisa esas sustituciones. El ejemplo de código está en [Script_Greeting.cpp](Scripts/Script_Greeting.cpp). Usa `Animator::SetTrigger`. Para parámetros persistentes puedes usar `SetBool`, `SetFloat` y `SetLayerWeight`.

## Trabaja con tu modelo

- Importa un GLB o glTF con esqueleto y añádelo a la escena. El importador admite un esqueleto por archivo y cuatro influencias por vértice. No hace falta que incluya animaciones.
- Selecciona el personaje y pulsa **Abrir estudio de animación** en su inspector. Elige **Nuevo clip**, escribe el nombre y pulsa **Crear**. El archivo aparece en `Assets/Animations` y se abre en **Reposo**. Si quieres, cambia **Clip base**. Para mover el estudio usa su barra de título. Arrastra los ejes de la mano dentro del visor para cambiar la pose. El estudio genera controles a partir de la jerarquía y los nombres del modelo.
- En **Rig → Editar vínculos**, elige hueso, eje y factor. Usa **Vincular otro hueso** para que un solo valor mueva varios, por ejemplo para cerrar los dedos. Para IK de dos segmentos selecciona la mano o el pie como **Extremo IK** y mueve el objetivo en la vista. La guía define hacia dónde se dobla el codo o la rodilla.
- Elige un fotograma y cambia un valor para insertar una clave. Repite en otro fotograma. Ajusta la interpolación y usa **Deshacer** para revertir el último gesto. Al guardar se calculan las rotaciones de la IK. **Pose guardada** permite comparar el resultado con los controles editables.
- Arrastra la pestaña del estudio para desacoplarla y redimensionarla. Usa el botón derecho para girar, el central para desplazar y la rueda para acercarte. **Referencia de escena** alterna entre el personaje aislado y una copia de la escena. Pulsa **Actualizar escena** para renovar esa copia.
- **Guardar rig** conserva los vínculos en un archivo `.zealrig`. Al cargarlo se copian al clip. Comprueba los nombres y los ejes si cambias de personaje.

## Cara y diálogo

Prueba **Smile.zealanim → Cara → Joy**. En tu propio personaje puedes combinar formas faciales y huesos. Si falla la detección, activa **Control facial** en los vínculos correspondientes y asigna la forma o el hueso. Ajusta los controles individuales, da nombre a la expresión y pulsa **Guardar expresión**. Con **Guardar biblioteca** puedes reutilizarla en otro clip con los mismos nombres de control.

Un canal individual con claves tiene prioridad sobre la expresión en ese canal. La apertura de la boca durante una frase sigue el análisis de voz más la corrección manual.

Para probar **Voz** necesitas una grabación y un modelo con una forma o hueso que abra la boca. Orbit incluye el hueso Jaw y las formas Smile y BrowInnerUp. Añade tu grabación al proyecto, selecciona **Mandíbula** y **Audio** y espera a que se calcule la curva. **Auto Lip-Sync** repite el análisis. Reproduce el clip y retoca **Corrección** en los fotogramas necesarios. El análisis aproxima la apertura por intensidad y conserva las correcciones al volver a analizar. No distingue fonemas.

## Ejecuta la versión exportada

En Windows, abre `Builds/Orbit/Windows-x64/Orbit.exe` si has generado la exportación. Conserva junto al ejecutable las DLL, los shaders y la carpeta de recursos. El cambio a la API de runtime 9 requiere recompilar los módulos de scripts de proyectos anteriores.

Para repetir la comprobación automática desde esa carpeta en PowerShell, ejecuta `.\Orbit.exe --smoke-test --smoke-frames 120 --strict-scripts --screenshot orbit.tga`. Tras los primeros 20 fotogramas se registran los tiempos de CPU de animación y de GPU de la escena. Esta prueba usa un paso de tiempo fijo y audio sin dispositivo físico.

Para abrir la escena alternativa desde la carpeta de la exportación, usa `.\Orbit.exe --scene Assets/Scenes/Acceso.zealscene`.

Para regenerar los datos derivados de un clip, el editor acepta `--project <ruta-a-Orbit.zeal> --bake-animation Assets/Press.zealanim`. Este comando actualiza el archivo indicado. En un clip de diálogo también analiza el audio y conserva la curva de corrección.

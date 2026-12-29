# Validación de Orbit

Se ha usado Windows x64, CMake con Visual Studio 2022 en Release, CPU AMD Ryzen 5 7600X, NVIDIA GeForce RTX 3070 con controlador 621.47 y OpenGL 4.6. El paquete contiene el módulo de scripts y 32 archivos de recursos, incluidos los metadatos.

## Comprobaciones automáticas

- **ZealTests** pasó los 38 grupos. Las pruebas nuevas cubren importación con y sin clips, submallas y formas dispersas, esqueletos de 127 a 180 huesos, IK, máscaras, parámetros, eventos y la envolvente de audio.
- **Principal** compara las rotaciones del muslo de dos personajes durante 210 fotogramas de simulación. Uno saluda y sonríe. Las dos capas regresan a reposo y el parámetro Speed cambia entre carrera y reposo.
- **Acceso** compara la mano en 409 instantes separados por 1/120 s. El error entre la IK directa y la guardada es inferior a 2 mm. Las dos posiciones de destino se alcanzan con menos de 1 mm de error. Se comprueba el orden de los marcadores y el cierre de la boca en una pausa. Las medidas corresponden a este robot y a esta trayectoria.
- **Estudio** crea otra ventana GLFW oculta con un contexto gráfico separado. Se comprueba que muestra el fotograma 18 con la referencia de escena y vuelve a la ventana principal en el mismo fotograma. Las capturas permiten revisar el resultado.
- **Paquete** se extrae en una carpeta temporal ajena al repositorio. Se ejecutan Principal y Acceso por separado con scripts estrictos, 120 fotogramas y captura final.

## Coste observado en el reproductor

Cada caso usa una copia de la escena con 1, 8 o 32 robots en posiciones distintas. El paso es fijo a 60 Hz en 1280 × 720 con sincronización vertical activada. Se descartan 600 fotogramas y se miden tres intervalos de 1800 fotogramas. Los intervalos se expresan en tiempo de simulación. La CPU corresponde a la evaluación de animación y la GPU al conjunto de pases de la escena. El coste gráfico incluye otros efectos.

| Robots | Intervalo | CPU mediana (ms) | CPU p95 (ms) | GPU mediana (ms) | GPU p95 (ms) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 1 | 0,0056 | 0,0103 | 1,09466 | 1,14893 |
| 1 | 2 | 0,0056 | 0,0093 | 1,0793 | 1,13459 |
| 1 | 3 | 0,0056 | 0,0093 | 1,08749 | 1,14586 |
| 8 | 1 | 0,024 | 0,0408 | 1,23802 | 1,30867 |
| 8 | 2 | 0,0236 | 0,0414 | 1,22573 | 1,32915 |
| 8 | 3 | 0,02395 | 0,0374 | 1,20934 | 1,33734 |
| 32 | 1 | 0,08385 | 0,1398 | 1,38598 | 1,55853 |
| 32 | 2 | 0,0827 | 0,135 | 1,43411 | 1,63328 |
| 32 | 3 | 0,0835 | 0,133 | 1,42592 | 1,59949 |

Usa `./Measure-Orbit.ps1` desde la carpeta del proyecto para ejecutar la prueba contra la exportación de Windows. El script conserva las capturas y los registros en una copia temporal. El robot es sencillo, con 16 huesos y dos formas faciales. Los tiempos no se pueden extrapolar a personajes de alta densidad.

## Pruebas que quedan abiertas

- En Windows, arrastrar la ventana entre dos monitores físicos con escalas distintas, maximizar, minimizar y desconectar el segundo monitor. Verificar el foco y el puntero al recuperar el diseño.
- Repetir compilación, exportación y prueba de ventanas en Linux/X11.
- Probar una conversación grabada en un dispositivo real, con ambiente de fondo, y comprobar latencia y deriva durante los bucles. La muestra incluida usa pulsos sintéticos con silencios.
- Medir consumo de memoria tras 20 ciclos de apertura y cierre. Comparar un personaje de producción con más de 16 formas simultáneas, sombras y varios materiales en cada pase. Falta comparar la escena anterior al cambio en el mismo protocolo de rendimiento.

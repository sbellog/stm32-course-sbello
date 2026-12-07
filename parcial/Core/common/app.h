/*
 ==============================================================================
 app.h - INTERFAZ COMUN DE TODAS LAS ETAPAS
 ==============================================================================
   Declara las dos funciones que toda etapa (app_0_scan ... app_5_parcial) tiene que tener.
   main.c incluye este archivo y llama app_init() y app_loop() sin saber cual etapa se compilo;
   CMake escoge cual app.c entra al programa con la variable APP.

 LO INCLUYEN: main.c (y cada app.c que las implementa)

 QUE ES UN .h: aqui solo se DECLARAN las funciones, tipos y constantes que el
 modulo ofrece a los demas archivos (la "lista" de lo que se puede usar).
 El codigo de cada funcion esta en el .c del mismo nombre.
 El #ifndef / #define / #endif evita que el archivo se incluya dos veces
 en el mismo .c (si pasara, el compilador veria todo repetido y daria error).
 ==============================================================================
*/
#ifndef APP_H                           /* SI TODAVIA NO SE HA INCLUIDO ESTE ARCHIVO... */
#define APP_H                           /* ...LO MARCO COMO INCLUIDO Y SIGO */

/* ===== FUNCIONES PUBLICAS (EL CODIGO ESTA EN EL .c) ===== */
void app_init(void);   /* SE LLAMA UNA SOLA VEZ AL INICIO, DESPUES DEL RELOJ Y DEL LED */
void app_loop(void);   /* SE LLAMA UNA Y OTRA VEZ DENTRO DEL while (1) DEL main */

#endif                                  /* FIN DE LA PROTECCION CONTRA DOBLE INCLUSION */

/*
 ==============================================================================
 Nombre: Sara Ximena Bello Gomez
 PROYECTO FINAL - TALLER V - CASA AUTOMATIZADA CON LA HAL
 ==============================================================================

 QUE HACE EL EQUIPO

 Una maqueta de casa que se controla con un teclado 4x4 y muestra todo en una
 pantalla LCD de 20x4. Con una clave se abre la puerta principal; si se
 equivoca 3 veces se activa la alarma. Ademas (se va agregando por etapas):
 sensor de llama con buzzer, sensor de lluvia que cierra puertas y ventanas,
 fotoresistencia que prende las luces de noche, temperatura con un LM35 y
 servos que mueven las puertas y ventanas.

 DESCRIPCION DEL HARDWARE UTILIZADO (POR AHORA)

 - Tarjeta NUCLEO-F411RE (STM32F411RE). Reloj de 100 MHz con el PLL a partir
   del HSI de 16 MHz. Se alimenta y se programa por el USB del ST-LINK, que
   tambien es el puerto serial (USART2) que se ve en el computador.
 - Pantalla LCD 20x4 (controlador HD44780) con modulo I2C PCF8574 por detras.
   Direccion I2C 0x24 (puentes A0 y A1 soldados). Se alimenta con 5 V.
 - Modulo Tiny RTC DS1307, direccion I2C 0x68. Se alimenta con 5 V y comparte
   el bus I2C con la LCD.
 - Teclado matricial 4x4 de membrana (8 cables: 4 filas y 4 columnas). No
   necesita alimentacion: solo une una fila con una columna al oprimir.
 - Sensor de temperatura LM35 (TO-92), alimentado con 5 V, 10 mV por grado.
   Condensador de 100 nF entre +5 V y GND pegado al sensor.
   Patas con la cara plana al frente: +5 V, salida, GND.
 - Modulo sensor de llama (comparador LM393 con potenciometro), alimentado
   con 3.3 V. Su salida DO vale 0 cuando ve fuego.
 - Sensor de lluvia FC-37 (placa + modulo LM393 con potenciometro),
   alimentado con 3.3 V. Su salida DO vale 0 cuando la placa esta mojada.
 - Buzzer activo de 5 V manejado con un transistor 2N2222: base a PA8 con
   1 kohm, emisor a GND, buzzer entre +5 V y el colector, y un diodo en
   paralelo con el buzzer (raya hacia +5 V).
 - LEDs indicadores: rojo de incendio y azul de lluvia con 220 ohm, y un LED
   RGB de catodo comun para la clave (pata larga a GND) con 470 ohm en el
   rojo y 1 kohm en el verde y en el azul.
 - LED verde LD2 de la tarjeta (heartbeat).
 - Todas las tierras van unidas.

 CONEXIONES (PIN DEL MICROCONTROLADOR -> ELEMENTO)

   PB8  -> SCL de la LCD y del RTC         (I2C1, funcion alterna AF04)
   PB9  <-> SDA de la LCD y del RTC        (I2C1, funcion alterna AF04)
   PC0  -> fila 1 del teclado (pin 1)      (salida, drenador abierto)
   PC1  -> fila 2 del teclado (pin 2)      (salida, drenador abierto)
   PC2  -> fila 3 del teclado (pin 3)      (salida, drenador abierto)
   PC3  -> fila 4 del teclado (pin 4)      (salida, drenador abierto)
   PB13 <- columna 1 del teclado (pin 5)   (entrada con pull-up, CN10 pin 30)
   PB14 <- columna 2 del teclado (pin 6)   (entrada con pull-up, CN10 pin 28)
   PB15 <- columna 3 del teclado (pin 7)   (entrada con pull-up, CN10 pin 26)
   PB1  <- columna 4 del teclado (pin 8)   (entrada con pull-up, CN10 pin 24)
   PA0  <- salida del LM35                 (ADC1 canal 0, analogico)
   PB5  <- DO del sensor de llama          (interrupcion externa EXTI9_5, CN10 pin 29)
   PD2  <- DO del sensor de lluvia         (interrupcion externa EXTI2, CN7 pin 4)
   PB10 <- DO del modulo de la LDR         (interrupcion externa EXTI15_10, CN10 pin 25)
   PB6  -> base del 2N2222 luz de la sala  (salida digital, con 1 kohm, CN10 pin 17)
   PA11 -> base del 2N2222 luz habitacion 1 (salida digital, con 1 kohm, CN10 pin 14)
   PA12 -> base del 2N2222 luz habitacion 2 (salida digital, con 1 kohm, CN10 pin 12)
   PA6  -> senal del servo 1, puerta principal  (TIM3_CH1, AF2, con 220 ohm)
   PA7  -> senal del servo 2, puerta hab. 1     (TIM3_CH2, AF2, con 220 ohm)
   PB0  -> senal del servo 3, puerta hab. 2     (TIM3_CH3, AF2, con 220 ohm)
   PC9  -> senal del servo 4, ventana           (TIM3_CH4, AF2, con 220 ohm)
   PA8  -> base del 2N2222 del buzzer      (salida digital, con 1 kohm)
   PC10 -> LED rojo de incendio            (salida digital)
   PC11 -> LED azul de lluvia              (salida digital)
   PC7  -> rojo del LED RGB                (salida digital, con 470 ohm)
   PC8  -> verde del LED RGB               (salida digital, con 1 kohm)
   PC6  -> azul del LED RGB                (salida digital, con 1 kohm)
   PA2  -> TX de la USART2 hacia el ST-LINK (funcion alterna AF07)
   PA3  <- RX de la USART2 desde el ST-LINK (funcion alterna AF07)
   PA5  -> LED verde LD2                   (salida digital)

 TIMERS UTILIZADOS (UNO POR TAREA)

   TIM10 (16 bits): heartbeat. Interrupcion cada 250 ms para cambiar el LD2.
   TIM9  (16 bits): barrido del teclado. Interrupcion cada 2 ms.
   TIM11 (16 bits): ritmo del buzzer y del LED de incendio. Cada 250 ms.
   TIM3  (16 bits): PWM de 50 Hz para los 4 servos (un canal por servo, sin
                    interrupcion). 1 cuenta = 1 us, periodo = 20 ms.
   TIM2  (32 bits): dispara el ADC 100 veces por segundo (senal TRGO, sin
                    interrupcion). El DMA2 guarda las muestras del LM35.
   SysTick (1 ms) : base de tiempo de la HAL (HAL_GetTick) para los tiempos
                    de la maquina de estados (por ejemplo, cuanto dura un
                    mensaje en la pantalla).

 DESCRIPCION DEL SOFTWARE

 - Esta hecho con la libreria HAL de ST. El main() solo inicializa (HAL,
   reloj y LED) y despues llama app_loop() para siempre.
 - Organizacion de carpetas:
     Core/Src     : main.c, vectores de interrupcion (stm32f4xx_it.c) y
                    arranque del micro.
     common/      : un archivo por periferico (i2c_bus, lcd, rtc, keypad,
                    lm35, sensors, alarm, leds, servo, serial, heartbeat, system). Aqui esta el COMO se maneja
                    cada modulo.
     app_0_scan ... app_8_servo: etapas de prueba de cada componente.
     app_9_casa   : el programa completo de la casa. Cada una tiene su app.c
                    y se escoge cual se compila con la variable APP en CMake.
 - Las interrupciones solo levantan banderas. La maquina de estados (FSM) de
   cada app.c las convierte en eventos con get_next_event() y hace el trabajo
   en el while(1), sin delays que la bloqueen.

 ESTE MAIN ES EL MISMO PARA TODAS LAS ETAPAS DE PRUEBA.
 LO QUE CAMBIA ES EL app.c QUE SE COMPILA, Y ESO SE ESCOGE CON LA VARIABLE
 APP EN CMAKE (.vscode/settings.json): scan, lcd, rtc, teclado, temperatura,
 llama, lluvia O casa.
 ==============================================================================
*/
#include "stm32f4xx_hal.h"
#include "system.h"
#include "heartbeat.h"
#include "keypad.h"
#include "alarm.h"
#include "app.h"

/* ---------------------------------------------------------------------------
 * main()
 * QUE HACE : Punto de entrada: inicializa todo y repite la maquina de estados para
 *            siempre.
 * COMO     : HAL_Init, reloj a 100 MHz, LED y app_init(); despues while(1) con
 *            app_loop().
 * LA LLAMA : Reset_Handler (startup_stm32f411xx.S) despues del reset.
 * --------------------------------------------------------------------------- */
int main(void)                                               /* PUNTO DE ENTRADA: LO LLAMA Reset_Handler (startup_stm32f411xx.S) DESPUES DE COPIAR .data Y LIMPIAR .bss */
{
    HAL_Init();                                              /* HAL: FLASH_ACR (PREFETCH, CACHES), NVIC (GRUPO DE PRIORIDADES), SYSTICK = 1 ms, LLAMA HAL_MspInit */
    SystemClock_Config();                                    /* RCC + PWR + FLASH: HSI 16 MHz -> PLL -> 100 MHz (VER system.c) */
    heartbeat_init(250U);                                    /* PA5 SALIDA + TIM10 (PSC 9999, ARR 2499) CON INTERRUPCION: LED CADA 250 ms */
    app_init();                                              /* LO QUE NECESITE LA ETAPA QUE SE COMPILO (VER SU app.c) */

    while (1) {                                              /* CICLO INFINITO: UN MICRO NUNCA TERMINA SU PROGRAMA */
        app_loop();                                          /* UNA PASADA DE LA MAQUINA DE ESTADOS (NUNCA SE BLOQUEA) */
    }
}

/* CALLBACKS DE LA HAL (SOLO ATIENDEN EL EVENTO Y REGRESAN, SIN LOGICA DE LA FSM) */

/* COMPARTIDA POR TODOS LOS TIMERS: SIEMPRE REVISAR htim->Instance */
/* ---------------------------------------------------------------------------
 * HAL_TIM_PeriodElapsedCallback()
 * QUE HACE : Atiende el desborde de cualquier timer con interrupcion.
 * COMO     : Revisa htim->Instance: si es el TIM10 cambia el LED; si es el TIM9
 *            avisa que toca leer la siguiente fila del teclado; si es el TIM11
 *            avisa que toca cambiar el buzzer.
 * LA LLAMA : La HAL, desde HAL_TIM_IRQHandler (vectores del TIM10 y del TIM9).
 * --------------------------------------------------------------------------- */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)  /* LA LLAMA HAL_TIM_IRQHandler CUANDO UIF = 1 EN EL TIMx_SR DE CUALQUIER TIMER CON UIE = 1 */
{
    if (htim->Instance == TIM10) {                           /* ES EL TIM10 (EL DEL LED)? */
        heartbeat_toggle();                                  /* INVIERTO PA5: LED CADA 250 ms, PASE LO QUE PASE EN LA FSM */
    }
    else if (htim->Instance == TIM9) {                       /* ES EL TIM9 (EL DEL TECLADO)? */
        keypad_tick_elapsed();                               /* SOLO LEVANTO LA BANDERA: EL BARRIDO LO HACE LA FSM */
    }
    else if (htim->Instance == TIM11) {                      /* ES EL TIM11 (EL RITMO DEL BUZZER)? */
        alarm_tick_elapsed();                                /* SOLO LEVANTO LA BANDERA: EL PARPADEO LO HACE LA FSM */
    }
}

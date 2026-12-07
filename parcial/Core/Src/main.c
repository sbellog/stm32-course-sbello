/*
 ==============================================================================
 Nombre: Sara Ximena Bello Gomez
 PARCIAL - TALLER V - LCD 20x4 + RTC DS1307 (I2C) + JOYSTICK (ADC + DMA)
                      + MOTOR DC CON ENCODER (DRV8833) + MCO1, CON LA HAL
 ==============================================================================

 QUE HACE EL EQUIPO

 El equipo muestra en una pantalla LCD de 20x4 la fecha y la hora que lleva
 un reloj de tiempo real (DS1307), deja cambiarlas con un joystick, mueve un
 motor DC y mide su velocidad con el encoder, y lee las dos salidas del
 joystick con el ADC a una frecuencia de muestreo que se puede cambiar.
 Ademas saca una senal de reloj por el pin PA8 (MCO1) y todo se puede
 consultar o cambiar con comandos por la terminal serial (UART).

 Tiene dos modos. El SW del joystick (o el boton azul B1) cambia de modo:
   MODO JOYSTICK: un cursor recorre los campos DIA, MES, ANIO, HORA, MIN, SEG
                  y MOTOR. Izquierda/derecha = cambiar de campo,
                  arriba/abajo = subir/bajar el valor. La fecha y la hora se
                  guardan en el DS1307; el campo MOTOR cambia el PWM de 10 en 10 %.
   MODO SERIAL  : la LCD muestra X y Y del joystick en cuentas y en voltios.
                  Desde la terminal se pide la captura de 512 muestras por
                  canal y despues se imprimen.
 Los comandos por la UART funcionan en los dos modos.

 DESCRIPCION DEL HARDWARE UTILIZADO

 - Tarjeta NUCLEO-F411RE (STM32F411RE). Reloj de 100 MHz con el PLL a partir
   del HSI de 16 MHz. Se alimenta y se programa por el USB del ST-LINK, que
   tambien es el puerto serial (USART2) que se ve en el computador.
 - Pantalla LCD 20x4 (controlador HD44780) con modulo I2C PCF8574 por detras.
   Direccion I2C 0x24 (puentes A0 y A1 soldados). Se alimenta con 5 V.
 - Modulo Tiny RTC DS1307 con su cristal de 32.768 kHz y una pila CR2032, para
   que no pierda la hora al quitar la alimentacion. Direccion I2C 0x68.
   Se alimenta con 5 V. Comparte el bus I2C con la LCD.
 - Joystick analogico de 2 ejes con boton (SW). Se alimenta con 3.3 V para que
   sus salidas nunca pasen de 3.3 V (el maximo que mide el ADC).
   El SW tiene un filtro RC para el antirrebote: resistencia de 10 k a 3.3 V
   (pull-up), resistencia de 1 k en serie y condensador de 100 nF a GND.
 - Driver DRV8833 (puente H doble, se usa un solo canal). VM = alimentacion
   del motor, EEP conectado a 3.3 V para que el driver este encendido.
 - Motor DC JGA25-370 con caja reductora (34:1) y encoder Hall de 11 pulsos
   por vuelta del motor, con dos canales A y B desfasados.
 - LED verde LD2 de la tarjeta (heartbeat) y boton azul B1 de la tarjeta.
 - Todas las tierras (NUCLEO, modulos, driver y fuente del motor) van unidas.

 CONEXIONES (PIN DEL MICROCONTROLADOR -> ELEMENTO)

   PB8  -> SCL de la LCD y del RTC         (I2C1, funcion alterna AF04)
   PB9  <-> SDA de la LCD y del RTC        (I2C1, funcion alterna AF04)
   PA0  <- VRX del joystick                (ADC1 canal 0, analogico)
   PA1  <- VRY del joystick                (ADC1 canal 1, analogico)
   PA4  <- SW del joystick (despues del RC) (interrupcion externa EXTI4)
   PC13 <- boton azul B1                   (interrupcion externa EXTI15_10)
   PA10 -> IN1 del DRV8833                 (TIM1 canal 3, funcion alterna AF01)
   PA9  -> IN2 del DRV8833                 (TIM1 canal 2, funcion alterna AF01)
   PA6  <- canal A del encoder             (TIM3 canal 1, funcion alterna AF02)
   PA7  <- canal B del encoder             (TIM3 canal 2, funcion alterna AF02)
   PA8  -> MCO1 (salida de reloj)          (funcion alterna AF00)
   PA2  -> TX de la USART2 hacia el ST-LINK (funcion alterna AF07)
   PA3  <- RX de la USART2 desde el ST-LINK (funcion alterna AF07)
   PA5  -> LED verde LD2                   (salida digital)
   Salidas del DRV8833: OUT1 y OUT2 -> los dos cables del motor.

 TIMERS UTILIZADOS

   TIM10 (16 bits): heartbeat. Interrupcion cada 250 ms para cambiar el LD2.
   TIM1  (16 bits): PWM del motor a 20 kHz (ARR = 4999) en los canales 2 y 3.
   TIM2  (32 bits): dispara el ADC. Cada vez que se desborda manda la senal
                    TRGO y el ADC convierte los 2 canales. Por defecto 20 kHz.
   TIM3  (16 bits): modo encoder x4. Su contador sube o baja segun el sentido.
   TIM9  (16 bits): antirrebote del SW y de B1. Cuenta 30 ms una sola vez.
   SysTick (1 ms) : base de tiempo de la HAL (HAL_GetTick) para los periodos
                    de la maquina de estados.

 DESCRIPCION DEL SOFTWARE

 - Esta hecho con la libreria HAL de ST. El main() solo inicializa (HAL,
   reloj, LED, MCO1 y la aplicacion) y despues llama app_loop() para siempre.
 - Organizacion de carpetas:
     Core/Src     : main.c, vectores de interrupcion (stm32f4xx_it.c) y
                    arranque del micro.
     common/      : un archivo por periferico (i2c_bus, lcd, rtc, joystick,
                    motor, encoder, serial, mco, heartbeat, system). Aqui esta
                    el COMO se maneja cada modulo.
     app_0_scan ... app_5_parcial: etapas de prueba. Cada una tiene su app.c
                    y se escoge cual se compila con la variable APP en CMake.
                    app_5_parcial es el programa completo del parcial.
 - ADC: 12 bits, 2 canales en modo scan, disparado por el TIM2 (EXTSEL y EXTEN)
   y con DMA circular que deja las muestras en memoria sin usar la CPU.
   Al pedir una captura se llenan dos arreglos de 512 muestras (X y Y).
 - UART: 115200 baudios, 8N1. Recibe por DMA y la interrupcion IDLE avisa
   cuando llega una linea. El parser parte la linea en palabras y un switch
   ejecuta el comando. Escribiendo help se ve la lista de comandos.
 - I2C: 100 kHz. La LCD trabaja en modo de 4 bits a traves del PCF8574; el
   DS1307 guarda segundos, minutos, horas, dia, mes y anio en BCD.
 - Maquina de estados (FSM) en app_5_parcial/app.c: las interrupciones solo
   levantan banderas, get_next_event() las convierte en UN evento a la vez y
   cada estado hace una sola tarea y regresa a STATE_IDLE. El while(1) nunca
   se bloquea (no hay delays). La tabla de estados esta al inicio de app.c.

 ESTE MAIN ES EL MISMO PARA TODAS LAS ETAPAS DE PRUEBA.
 LO QUE CAMBIA ES EL app.c QUE SE COMPILA, Y ESO SE ESCOGE CON LA VARIABLE
 APP EN CMAKE (.vscode/settings.json): scan, lcd, joystick, motor, rtc O parcial.
 ==============================================================================
*/
#include "stm32f4xx_hal.h"
#include "system.h"
#include "heartbeat.h"
#include "mco.h"
#include "app.h"
#include "joystick.h"

/* ---------------------------------------------------------------------------
 * main()
 * QUE HACE : Punto de entrada: inicializa todo y repite la maquina de estados para
 *            siempre.
 * COMO     : HAL_Init, reloj a 100 MHz, LED, MCO1 y app_init(); despues while(1)
 *            con app_loop().
 * LA LLAMA : Reset_Handler (startup_stm32f411xx.S) despues del reset.
 * --------------------------------------------------------------------------- */
int main(void)                                               /* PUNTO DE ENTRADA: LO LLAMA Reset_Handler (startup_stm32f411xx.S) DESPUES DE COPIAR .data Y LIMPIAR .bss */
{
    HAL_Init();                                              /* HAL: FLASH_ACR (PREFETCH, CACHES), NVIC (GRUPO DE PRIORIDADES), SYSTICK_LOAD/CTRL = 1 ms CON EL HSI, LLAMA HAL_MspInit */
    SystemClock_Config();                                    /* RCC + PWR + FLASH: HSI 16 MHz -> PLL -> 100 MHz (VER system.c) */
    heartbeat_init(250U);                                    /* PA5 SALIDA + TIM10 (PSC 9999, ARR 2499) CON INTERRUPCION: LED CADA 250 ms */
    mco_init();                                              /* PWR_CR DBP, RCC_BDCR LSEON, RCC_CFGR MCO1/MCO1PRE Y PA8 EN AF0: PLL / 5 = 20 MHz */
    app_init();                                              /* UART, I2C, LCD, RTC, ADC+DMA+TIM2, BOTONES+TIM9, MOTOR TIM1, ENCODER TIM3 (VER app.c) */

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
 *            termina el antirrebote.
 * LA LLAMA : La HAL, desde HAL_TIM_IRQHandler (vectores del TIM10 y del TIM9).
 * --------------------------------------------------------------------------- */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)  /* LA LLAMA HAL_TIM_IRQHandler CUANDO UIF = 1 EN EL TIMx_SR DE CUALQUIER TIMER CON UIE = 1 */
{
    if (htim->Instance == TIM10) {                           /* htim->Instance ES LA DIRECCION DE LOS REGISTROS: TIM10 = 0x40014400? */
        heartbeat_toggle();                                  /* INVIERTO PA5 (GPIOA_ODR BIT 5): LED CADA 250 ms, PASE LO QUE PASE EN LA FSM */
    }
    else if (htim->Instance == TIM9) {                       /* O ES EL TIM9 (0x40014000), EL DEL ANTIRREBOTE? */
        joystick_debounce_elapsed();                         /* APAGA EL TIM9 Y SI EL PIN SIGUE EN 0 LEVANTA LA BANDERA DEL BOTON */
    }
}

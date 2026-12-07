/*
 ==============================================================================
 stm32f4xx_it.c - VECTORES DE INTERRUPCION DEL PARCIAL
 ==============================================================================
 QUE ES UN VECTOR DE INTERRUPCION
   Cuando un periferico levanta una bandera (por ejemplo UIF del TIM10) y su
   interrupcion esta habilitada en el periferico y en el NVIC, la CPU deja lo
   que estaba haciendo, guarda sus registros en la pila y salta a la direccion
   que esta en la tabla de vectores (startup_stm32f411xx.S). Esa direccion es
   una de las funciones de este archivo. Al terminar, la CPU vuelve a donde iba.

 LOS NOMBRES NO SON ARBITRARIOS
   Deben coincidir exactamente con los de la tabla de vectores. Si un nombre
   esta mal escrito, el arranque usa Default_Handler (un ciclo infinito) y el
   programa se cuelga.

 QUE HACE CADA VECTOR
   Solo le pasa el control a la HAL. La HAL lee el registro de estado del
   periferico, mira que bandera se levanto, la limpia (si no se limpia, la
   interrupcion se repite para siempre) y llama al callback que corresponde:
     SysTick          -> HAL_IncTick() (cuenta de ms)
     TIM10 / TIM9     -> HAL_TIM_PeriodElapsedCallback            (Src/main.c)
     ADC1 / DMA2 S0   -> callbacks del ADC                        (common/joystick.c)
     EXTI4 / EXTI15_10-> HAL_GPIO_EXTI_Callback                   (common/joystick.c)
     USART2 / DMA1 S5 -> HAL_UARTEx_RxEventCallback               (common/serial.c)

 PRIORIDADES EN EL NVIC (NUMERO MAS BAJO = MAS IMPORTANTE)
   Las fija cada modulo con HAL_NVIC_SetPriority en su init. El LED (TIM10)
   tiene la prioridad mas baja (3).
 ==============================================================================
*/
#include "stm32f4xx_hal.h"

/* HANDLES DEFINIDOS EN LOS MODULOS DE common/ */
extern UART_HandleTypeDef huart2;                            /* HANDLE DE LA USART2, DEFINIDO EN serial.c */
extern DMA_HandleTypeDef  hdma_usart2_rx;                    /* HANDLE DEL DMA1 STREAM 5 (RX DE LA USART2), EN serial.c */
extern TIM_HandleTypeDef  htim10;                            /* HANDLE DEL TIM10 (LED), EN heartbeat.c */
extern ADC_HandleTypeDef  hadc1;                             /* HANDLE DEL ADC1, EN joystick.c */
extern DMA_HandleTypeDef  hdma_adc1;                         /* HANDLE DEL DMA2 STREAM 0 (ADC1), EN joystick.c */
extern TIM_HandleTypeDef  htim9;                             /* HANDLE DEL TIM9 (ANTIRREBOTE), EN joystick.c */

/* SYSTICK CADA 1 ms: BASE DE TIEMPO DE LA HAL (HAL_GetTick, HAL_Delay Y LOS TIMEOUTS) */
/* ---------------------------------------------------------------------------
 * SysTick_Handler()
 * QUE HACE : Cuenta milisegundos: es el reloj de HAL_GetTick().
 * COMO     : Suma 1 a uwTick con HAL_IncTick().
 * LA LLAMA : El SysTick del nucleo, cada 1 ms.
 * --------------------------------------------------------------------------- */
void SysTick_Handler(void)                                   /* EXCEPCION DEL SYSTICK: EL CONTADOR DE 24 BITS DEL NUCLEO LLEGA A 0 CADA 1 ms */
{
    HAL_IncTick();                                           /* uwTick++ : DE AQUI SALE HAL_GetTick() QUE USA LA FSM PARA LOS PERIODOS */
}

/* TIM10: LED CADA 250 ms -> HAL_TIM_PeriodElapsedCallback.
   COMPARTE EL VECTOR CON EL UPDATE DEL TIM1 (MOTOR), QUE NO TIENE INTERRUPCIONES PRENDIDAS */
/* ---------------------------------------------------------------------------
 * TIM1_UP_TIM10_IRQHandler()
 * QUE HACE : Atiende el desborde del TIM10 (LED).
 * COMO     : HAL_TIM_IRQHandler revisa UIF, la limpia y llama
 *            HAL_TIM_PeriodElapsedCallback.
 * LA LLAMA : El NVIC, cada 250 ms.
 * --------------------------------------------------------------------------- */
void TIM1_UP_TIM10_IRQHandler(void)                          /* VECTOR 25 DE LA TABLA: LO COMPARTEN EL UPDATE DEL TIM1 Y EL TIM10 */
{
    HAL_TIM_IRQHandler(&htim10);                             /* LEE TIM10_SR: SI UIF = 1 Y UIE = 1, LIMPIA UIF Y LLAMA HAL_TIM_PeriodElapsedCallback */
}

/* TIM9: FIN DE LOS 30 ms DEL ANTIRREBOTE -> HAL_TIM_PeriodElapsedCallback.
   COMPARTE EL VECTOR CON EL BREAK DEL TIM1, QUE TAMPOCO SE USA */
/* ---------------------------------------------------------------------------
 * TIM1_BRK_TIM9_IRQHandler()
 * QUE HACE : Atiende el desborde del TIM9 (fin del antirrebote).
 * COMO     : HAL_TIM_IRQHandler limpia UIF y llama HAL_TIM_PeriodElapsedCallback.
 * LA LLAMA : El NVIC, 30 ms despues de oprimir un boton.
 * --------------------------------------------------------------------------- */
void TIM1_BRK_TIM9_IRQHandler(void)                          /* VECTOR 24: LO COMPARTEN EL BREAK DEL TIM1 Y EL TIM9 */
{
    HAL_TIM_IRQHandler(&htim9);                              /* LEE TIM9_SR: LIMPIA UIF Y LLAMA HAL_TIM_PeriodElapsedCallback (ANTIRREBOTE) */
}

/* ADC1: SOLO PARA ENTERARSE DEL OVERRUN -> HAL_ADC_ErrorCallback */
/* ---------------------------------------------------------------------------
 * ADC_IRQHandler()
 * QUE HACE : Atiende el error de overrun del ADC1.
 * COMO     : HAL_ADC_IRQHandler revisa OVR, la limpia y llama
 *            HAL_ADC_ErrorCallback.
 * LA LLAMA : El NVIC, solo si hay overrun.
 * --------------------------------------------------------------------------- */
void ADC_IRQHandler(void)                                    /* VECTOR DEL ADC1 (SOLO SE USA PARA EL ERROR DE OVERRUN) */
{
    HAL_ADC_IRQHandler(&hadc1);                              /* LEE ADC_SR: SI OVR = 1 LO LIMPIA Y LLAMA HAL_ADC_ErrorCallback */
}

/* DMA2 STREAM 0: MITAD Y FINAL DEL BUFFER DEL ADC
   -> HAL_ADC_ConvHalfCpltCallback Y HAL_ADC_ConvCpltCallback */
/* ---------------------------------------------------------------------------
 * DMA2_Stream0_IRQHandler()
 * QUE HACE : Atiende los avisos del DMA del ADC (mitad y final del buffer).
 * COMO     : HAL_DMA_IRQHandler revisa HTIF0/TCIF0, las limpia y llama el callback
 *            de mitad o de final.
 * LA LLAMA : El NVIC, cada 512 muestras.
 * --------------------------------------------------------------------------- */
void DMA2_Stream0_IRQHandler(void)                           /* VECTOR DEL DMA2 STREAM 0 (EL QUE COPIA LAS MUESTRAS DEL ADC) */
{
    HAL_DMA_IRQHandler(&hdma_adc1);                          /* LEE DMA2_LISR: HTIF0 (MITAD) -> ConvHalfCpltCallback, TCIF0 (FINAL) -> ConvCpltCallback; LIMPIA CON DMA2_LIFCR */
}

/* USART2: LINEA EN REPOSO (IDLE) Y ERRORES -> HAL_UARTEx_RxEventCallback */
/* ---------------------------------------------------------------------------
 * USART2_IRQHandler()
 * QUE HACE : Atiende la USART2: linea quieta (IDLE) o errores.
 * COMO     : HAL_UART_IRQHandler revisa IDLE y los errores y llama el callback que
 *            corresponde.
 * LA LLAMA : El NVIC, al terminar de llegar un comando.
 * --------------------------------------------------------------------------- */
void USART2_IRQHandler(void)                                 /* VECTOR DE LA USART2 */
{
    HAL_UART_IRQHandler(&huart2);                            /* LEE USART2_SR: SI IDLE = 1 (LA LINEA RX QUEDO QUIETA) LA LIMPIA Y LLAMA HAL_UARTEx_RxEventCallback */
}

/* DMA1 STREAM 5: RECEPCION DE LA USART2 (BUFFER LLENO) -> HAL_UARTEx_RxEventCallback */
/* ---------------------------------------------------------------------------
 * DMA1_Stream5_IRQHandler()
 * QUE HACE : Atiende el DMA de recepcion de la USART2.
 * COMO     : HAL_DMA_IRQHandler revisa si el buffer de 32 bytes se lleno y avisa a
 *            la UART.
 * LA LLAMA : El NVIC, si llegan 32 bytes seguidos.
 * --------------------------------------------------------------------------- */
void DMA1_Stream5_IRQHandler(void)                           /* VECTOR DEL DMA1 STREAM 5 (RECEPCION DE LA USART2) */
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx);                     /* LEE DMA1_HISR: SI EL BUFFER DE 32 BYTES SE LLENO (TCIF5) AVISA CON HAL_UARTEx_RxEventCallback */
}

/* EXTI4: SW DEL JOYSTICK EN PA4 -> HAL_GPIO_EXTI_Callback */
/* ---------------------------------------------------------------------------
 * EXTI4_IRQHandler()
 * QUE HACE : Atiende el flanco de bajada del SW del joystick (PA4).
 * COMO     : HAL_GPIO_EXTI_IRQHandler limpia el bit 4 de EXTI_PR y llama
 *            HAL_GPIO_EXTI_Callback.
 * LA LLAMA : El NVIC, al oprimir el SW.
 * --------------------------------------------------------------------------- */
void EXTI4_IRQHandler(void)                                  /* VECTOR DE LA LINEA EXTI 4 (PA4 = SW DEL JOYSTICK) */
{
    HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_4);                    /* LEE EXTI_PR, BIT 4: SI ESTA EN 1 LO LIMPIA (ESCRIBIENDO 1) Y LLAMA HAL_GPIO_EXTI_Callback */
}

/* EXTI15_10: BOTON AZUL B1 EN PC13 (LAS LINEAS 10 A 15 COMPARTEN VECTOR) -> HAL_GPIO_EXTI_Callback */
/* ---------------------------------------------------------------------------
 * EXTI15_10_IRQHandler()
 * QUE HACE : Atiende el flanco de bajada del boton azul B1 (PC13).
 * COMO     : HAL_GPIO_EXTI_IRQHandler limpia el bit 13 de EXTI_PR y llama
 *            HAL_GPIO_EXTI_Callback.
 * LA LLAMA : El NVIC, al oprimir B1.
 * --------------------------------------------------------------------------- */
void EXTI15_10_IRQHandler(void)                              /* VECTOR COMPARTIDO DE LAS LINEAS EXTI 10 A 15 */
{
    HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_13);                   /* LEE EXTI_PR, BIT 13 (PC13 = B1): LO LIMPIA Y LLAMA HAL_GPIO_EXTI_Callback */
}

/*
 ==============================================================================
 system.c - RELOJ DEL MICRO (RCC + PWR + FLASH) Y MANEJO DE ERRORES
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Al hacer reset el STM32F411 arranca con el HSI (oscilador RC interno de
   16 MHz). El programa necesita 100 MHz, que es el maximo del F411, asi que
   SystemClock_Config() configura el PLL y cambia el reloj del sistema.
   main() la llama justo despues de HAL_Init() y antes de configurar cualquier
   periferico, porque los timers, la UART y el I2C calculan sus valores con
   la frecuencia del bus en el que estan.

 PERIFERICOS Y REGISTROS QUE SE TOCAN (LOS ESCRIBE LA HAL POR DENTRO)
   RCC_APB1ENR : bit PWREN, prende el reloj del bloque PWR.
   PWR_CR      : bits VOS = escala 1 del regulador (necesaria para > 84 MHz).
   RCC_CR      : HSION (prender el HSI), HSIRDY (HSI listo), PLLON, PLLRDY.
   RCC_PLLCFGR : PLLSRC (fuente del PLL = HSI), PLLM, PLLN, PLLP, PLLQ.
   FLASH_ACR   : LATENCY = 3 estados de espera para leer la flash a 100 MHz.
   RCC_CFGR    : SW = PLL (reloj del sistema), HPRE (AHB), PPRE1 (APB1),
                 PPRE2 (APB2). SWS confirma que el cambio se hizo.
   SysTick     : la HAL lo reprograma (LOAD) para que siga dando 1 ms.

 ORDEN (EL ORDEN IMPORTA)
   1. Regulador en escala 1.
   2. HSI encendido y PLL configurado y encendido; esperar PLLRDY.
   3. Latencia de la flash en 3 ANTES de subir la frecuencia.
   4. Divisores de los buses y cambio del SYSCLK al PLL.

 ARBOL DE RELOJES RESULTANTE
   HSI 16 MHz -> /M=8 -> 2 MHz -> xN=100 -> VCO 200 MHz -> /P=2 -> SYSCLK 100 MHz
   AHB  (HCLK)  = 100 MHz -> CPU, memoria, DMA
   APB1 (PCLK1) = 50 MHz  -> USART2, I2C1, TIM2, TIM3 (sus timers van a 100 MHz)
   APB2 (PCLK2) = 100 MHz -> TIM1, TIM9, TIM10, ADC1
 ==============================================================================
*/
#include "stm32f4xx_hal.h"
#include "system.h"

/* ================= CONFIGURACION DEL RELOJ ================= */
/* EL EXAMEN PIDE EL PROCESADOR A 100 MHz. USO EL HSI (16 MHz) CON EL PLL:
 *
 *   HSI 16 MHz / M (8) = 2 MHz  -> ENTRADA DEL PLL (DEBE ESTAR ENTRE 1 Y 2 MHz)
 *   2 MHz x N (100)    = 200 MHz -> VCO (DEBE ESTAR ENTRE 100 Y 432 MHz)
 *   200 MHz / P (2)    = 100 MHz -> SYSCLK
 *   200 MHz / Q (4)    = 50 MHz  -> USB/SDIO (NO SE USA, PERO DEBE SER VALIDO)
 *
 *   AHB  = 100 MHz (HCLK)
 *   APB1 = 50 MHz  (MAXIMO DEL F411). LOS TIMERS DE APB1 (TIM2..TIM5) VAN AL DOBLE: 100 MHz
 *   APB2 = 100 MHz (TIM1, TIM9..TIM11, ADC1, USART1)
 *
 * A 100 MHz CON 3.3 V LA FLASH NECESITA 3 TIEMPOS DE ESPERA (LATENCIA 3),
 * Y EL REGULADOR DEBE ESTAR EN ESCALA 1 (LA DE MAS RENDIMIENTO) */
/* ---------------------------------------------------------------------------
 * SystemClock_Config()
 * QUE HACE : Sube el reloj del micro de 16 MHz (HSI) a 100 MHz con el PLL y deja
 *            los buses AHB = 100 MHz, APB1 = 50 MHz y APB2 = 100 MHz.
 * COMO     : Prende PWR y pone el regulador en escala 1; configura el HSI y el PLL
 *            (M = 8, N = 100, P = 2, Q = 4); pone 3 estados de espera en la flash y
 *            cambia SYSCLK al PLL (registros RCC_CR, RCC_PLLCFGR, FLASH_ACR,
 *            RCC_CFGR).
 * LA LLAMA : main(), una sola vez, justo despues de HAL_Init().
 * --------------------------------------------------------------------------- */
void SystemClock_Config(void)                               /* CONFIGURA EL RELOJ A 100 MHz */
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};              /* ESTRUCTURA DE LA HAL PARA EL OSCILADOR Y EL PLL (RCC_CR Y RCC_PLLCFGR), TODO EN CERO */
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};              /* ESTRUCTURA PARA LOS DIVISORES DE LOS BUSES (RCC_CFGR), TODO EN CERO */

    /* 1. EL REGULADOR EN ESCALA 1 (NECESARIO PARA PASAR DE 84 MHz) */
    __HAL_RCC_PWR_CLK_ENABLE();                              /* RCC_APB1ENR, BIT PWREN = 1: PRENDO EL RELOJ DEL BLOQUE DE POTENCIA (PWR) */
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);  /* PWR_CR, BITS VOS = ESCALA 1: EL REGULADOR DA MAS RENDIMIENTO, NECESARIO PARA PASAR DE 84 MHz */

    /* 2. HSI PRENDIDO Y PLL CONFIGURADO A PARTIR DEL HSI */
    RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;  /* LE DIGO A LA HAL QUE VOY A CONFIGURAR EL HSI (OSCILADOR RC INTERNO) */
    RCC_OscInitStruct.HSIState            = RCC_HSI_ON;      /* RCC_CR, BIT HSION = 1: EL HSI QUEDA PRENDIDO */
    RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;  /* RCC_CR, BITS HSITRIM: CALIBRACION DE FABRICA (16 = VALOR POR DEFECTO) */
    RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_ON;      /* RCC_CR, BIT PLLON = 1: PRENDO EL PLL (LA HAL ESPERA A QUE PLLRDY = 1) */
    RCC_OscInitStruct.PLL.PLLSource       = RCC_PLLSOURCE_HSI;  /* RCC_PLLCFGR, BIT PLLSRC = 0: LA ENTRADA DEL PLL ES EL HSI */
    RCC_OscInitStruct.PLL.PLLM            = 8U;              /* RCC_PLLCFGR, BITS PLLM = 8: 16 MHz / 8 = 2 MHz A LA ENTRADA DEL VCO (DEBE ESTAR ENTRE 1 Y 2 MHz) */
    RCC_OscInitStruct.PLL.PLLN            = 100U;            /* RCC_PLLCFGR, BITS PLLN = 100: 2 MHz x 100 = 200 MHz EN EL VCO (ENTRE 100 Y 432 MHz) */
    RCC_OscInitStruct.PLL.PLLP            = RCC_PLLP_DIV2;   /* RCC_PLLCFGR, BITS PLLP = 00 (DIVIDE EN 2): 200 / 2 = 100 MHz = SYSCLK */
    RCC_OscInitStruct.PLL.PLLQ            = 4U;              /* RCC_PLLCFGR, BITS PLLQ = 4: 200 / 4 = 50 MHz PARA USB/SDIO (NO SE USA, PERO DEBE SER VALIDO) */
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {   /* LA HAL ESCRIBE RCC_CR Y RCC_PLLCFGR Y ESPERA HSIRDY Y PLLRDY */
        Error_Handler();                                     /* SI EL PLL NO ENGANCHA, ME QUEDO EN Error_Handler() */
    }

    /* 3. EL PLL COMO RELOJ PRINCIPAL. APB1 DIVIDIDO EN 2 PORQUE NO PUEDE PASAR DE 50 MHz */
    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |  /* VOY A CONFIGURAR EL SYSCLK Y LOS DIVISORES DE AHB, APB1 Y APB2 (RCC_CFGR) */
                                       RCC_CLOCKTYPE_PCLK1  | RCC_CLOCKTYPE_PCLK2;  /* PCLK1 = BUS APB1, PCLK2 = BUS APB2 */
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;  /* RCC_CFGR, BITS SW = 10: EL RELOJ DEL SISTEMA SALE DEL PLL (LA HAL ESPERA SWS = 10) */
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;      /* RCC_CFGR, BITS HPRE = SIN DIVIDIR: HCLK (AHB) = 100 MHz -> CPU, MEMORIA Y DMA */
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;        /* RCC_CFGR, BITS PPRE1 = /2: APB1 = 50 MHz (MAXIMO DE ESE BUS) -> USART2, I2C1, TIM2, TIM3 */
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;        /* RCC_CFGR, BITS PPRE2 = /1: APB2 = 100 MHz -> TIM1, TIM9, TIM10, ADC1 */

    /* 4. LATENCIA 3 PARA LA FLASH. LA HAL TAMBIEN REAJUSTA EL SYSTICK A 1 ms */
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK) {  /* FLASH_ACR, BITS LATENCY = 3 (LA HAL LOS PONE ANTES DE SUBIR LA FRECUENCIA) Y LUEGO ESCRIBE RCC_CFGR */
        Error_Handler();                                     /* SI NO SE PUDO CAMBIAR EL RELOJ, ME QUEDO EN Error_Handler() */
    }
}

/* ================= MANEJO DE ERRORES ================= */
/* SI ALGUNA FUNCION DE LA HAL FALLA, EL PROGRAMA LLEGA AQUI.
   APAGO TODAS LAS INTERRUPCIONES, ENTONCES EL LED LD2 DEJA DE PARPADEAR:
   ASI ME DOY CUENTA A SIMPLE VISTA DE QUE EL MICRO SE QUEDO ATASCADO */
/* ---------------------------------------------------------------------------
 * Error_Handler()
 * QUE HACE : Detiene el programa cuando alguna funcion de la HAL devuelve error.
 * COMO     : Apaga todas las interrupciones (el LED deja de parpadear) y se queda
 *            en un ciclo infinito; con el depurador se ve desde donde llego.
 * LA LLAMA : Cualquier init que reciba algo distinto de HAL_OK.
 * --------------------------------------------------------------------------- */
void Error_Handler(void)                                    /* SE LLAMA SI ALGO FALLA */
{
    __disable_irq();                                         /* INSTRUCCION CPSID i: LA CPU YA NO ATIENDE INTERRUPCIONES (EL LED DEL TIM10 SE CONGELA) */
    while (1) {                                              /* CICLO INFINITO: EL MICRO SE QUEDA AQUI A PROPOSITO */
        /* ME QUEDO AQUI; CON EL DEPURADOR PUEDO VER DESDE DONDE LLEGUE */
    }
}

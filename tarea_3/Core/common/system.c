/*
 * system.c
 * CONFIGURACION DEL RELOJ Y MANEJO DE ERRORES.
 * ESTO LO SAQUE DEL main.c PARA QUE TODAS LAS ETAPAS LO COMPARTAN.
 */
#include "stm32f4xx_hal.h"
#include "system.h"

/* ================= CONFIGURACION DEL RELOJ ================= */
/* USO EL OSCILADOR INTERNO HSI DE 16 MHz, SIN PLL.
   ASI EL MICRO Y LOS DOS BUSES (APB1 Y APB2) QUEDAN A 16 MHz */
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};     /* ESTRUCTURA PARA EL OSCILADOR, EN CERO */
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};     /* ESTRUCTURA PARA LOS DIVISORES, EN CERO */

    /* EL HSI YA VIENE PRENDIDO AL ENCENDER; SOLO CONFIRMO QUE LO VOY A USAR */
    RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;       /* VOY A CONFIGURAR EL HSI */
    RCC_OscInitStruct.HSIState            = RCC_HSI_ON;                   /* LO DEJO PRENDIDO */
    RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;   /* CALIBRACION DE FABRICA */
    RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_NONE;                 /* NO USO EL PLL */
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
        Error_Handler();                                                  /* SI FALLA, ME DETENGO */
    }

    /* ESCOJO EL HSI COMO RELOJ PRINCIPAL Y NO DIVIDO NINGUN BUS */
    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                                       RCC_CLOCKTYPE_PCLK1  | RCC_CLOCKTYPE_PCLK2;   /* CAMBIO TODOS LOS RELOJES */
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_HSI;  /* EL RELOJ PRINCIPAL SALE DEL HSI */
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;       /* HCLK = 16 MHz */
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;         /* APB1 = 16 MHz (AQUI ESTAN USART2, TIM2 Y TIM3) */
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;         /* APB2 = 16 MHz */

    /* A 16 MHz LA FLASH NO NECESITA TIEMPOS DE ESPERA (LATENCIA 0) */
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK) {
        Error_Handler();                                      /* SI FALLA, ME DETENGO */
    }
}

/* ================= MANEJO DE ERRORES ================= */
/* SI ALGUNA FUNCION DE LA HAL FALLA, EL PROGRAMA LLEGA AQUI.
   APAGO TODAS LAS INTERRUPCIONES, ENTONCES EL LED LD2 DEJA DE PARPADEAR:
   ASI ME DOY CUENTA A SIMPLE VISTA DE QUE EL MICRO SE QUEDO ATASCADO */
void Error_Handler(void)
{
    __disable_irq();     /* APAGO TODAS LAS INTERRUPCIONES: EL LED SE CONGELA */
    while (1) {
        /* ME QUEDO AQUI; CON EL DEPURADOR PUEDO VER DESDE DONDE LLEGUE */
    }
}

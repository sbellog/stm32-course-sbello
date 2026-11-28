/*
 * app.c - ETAPA 1: UART POR POLLING
 * LA PLACA ENVIA TEXTO CON HAL_UART_Transmit Y LEE TECLAS CON HAL_UART_Receive.
 * LAS DOS FUNCIONES SE QUEDAN ESPERANDO, Y MIENTRAS ESPERAN EL MICRO NO HACE NADA MAS.
 * ESTA ETAPA SIRVE PARA VER ESE PROBLEMA: SI LLEGAN VARIAS LETRAS SEGUIDAS, SE PIERDEN.
 */
#include <stdio.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "system.h"

#define TX_TIMEOUT_MS   100U    /* LO MAXIMO QUE ESPERO PARA ENVIAR UN TEXTO */
#define RX_TIMEOUT_MS   10U     /* LO QUE ESPERO POR UNA TECLA EN CADA VUELTA DEL LAZO */
#define TICK_PERIOD_MS  1000U   /* CADA CUANTO IMPRIMO LA LINEA "tick" */

static UART_HandleTypeDef huart2;   /* ESTRUCTURA DE LA USART2 */

static void uart2_init(void);
static void uart2_send_text(const char *text);

/* SE EJECUTA UNA VEZ: CONFIGURO LA UART Y MANDO UN MENSAJE DE BIENVENIDA */
void app_init(void)
{
    uart2_init();
    uart2_send_text("\r\nStage 1: polling. Type something.\r\n");
}

/* CADA SEGUNDO IMPRIMO UNA LINEA "tick" PARA SABER QUE EL LAZO SIGUE VIVO.
   EL RESTO DEL TIEMPO ESPERO UNA TECLA Y LA MUESTRO */
void app_loop(void)
{
    static uint32_t last_tick_ms = 0U;      /* CUANDO IMPRIMI EL ULTIMO TICK (static: NO SE BORRA ENTRE VUELTAS) */
    static uint32_t tick_count = 0U;        /* CUANTOS TICKS VAN */
    uint8_t byte_aux;                       /* AQUI LLEGA LA TECLA */
    char msg[40];                           /* AQUI ARMO EL TEXTO QUE VOY A ENVIAR */

    /* 1. SI YA PASO UN SEGUNDO, IMPRIMO EL TICK CON EL TIEMPO ACTUAL */
    if ((HAL_GetTick() - last_tick_ms) >= TICK_PERIOD_MS) {
        last_tick_ms = HAL_GetTick();       /* GUARDO EL MOMENTO DE ESTE TICK */
        tick_count++;
        (void)snprintf(msg, sizeof msg, "tick %lu at %lu ms\r\n",
                       (unsigned long)tick_count, (unsigned long)last_tick_ms);   /* ARMO EL TEXTO */
        uart2_send_text(msg);               /* LO ENVIO */
    }

    /* 2. ESPERO HASTA 10 ms POR UNA TECLA. SI LLEGA, MUESTRO LA LETRA Y SU CODIGO */
    if (HAL_UART_Receive(&huart2, &byte_aux, 1U, RX_TIMEOUT_MS) == HAL_OK) {
        char shown = ((byte_aux >= 0x20U) && (byte_aux < 0x7FU)) ? (char)byte_aux : '.';  /* SI NO SE PUEDE MOSTRAR, PONGO UN PUNTO */
        (void)snprintf(msg, sizeof msg, "rx: '%c' 0x%02X\r\n", shown, byte_aux);         /* LETRA Y SU VALOR EN HEXADECIMAL */
        uart2_send_text(msg);
    }
}

/* CONFIGURACION DE LA USART2 */
/* 115200 BAUDIOS, 8 BITS, SIN PARIDAD, 1 BIT DE PARADA (8N1) EN PA2/PA3
   MISMO ORDEN QUE EL LED: RELOJES, PINES Y PERIFERICO */
static void uart2_init(void)
{
    GPIO_InitTypeDef gpio = {0};            /* ESTRUCTURA DE LOS PINES, EN CERO */

    /* 1. PRENDO LOS RELOJES: USART2 (BUS APB1) Y PUERTO A (SUS PINES) */
    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    /* 2. PINES: PA2 = TX (ENVIA) Y PA3 = RX (RECIBE), LOS DOS PARA LA USART2 CON AF7 */
    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3;   /* PA2 Y PA3 */
    gpio.Mode      = GPIO_MODE_AF_PP;           /* FUNCION ALTERNA: LOS MANEJA LA UART */
    gpio.Pull      = GPIO_PULLUP;               /* PULL-UP: LA LINEA EN REPOSO ESTA EN ALTO */
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;      /* VELOCIDAD ALTA PARA LOS DATOS */
    gpio.Alternate = GPIO_AF7_USART2;           /* AF7 = USART2 */
    HAL_GPIO_Init(GPIOA, &gpio);

    /* 3. LA UART: 115200 8N1, ENVIA Y RECIBE, SIN CONTROL DE FLUJO */
    huart2.Instance          = USART2;              /* USO LA USART2 (VA AL ST-LINK POR USB) */
    huart2.Init.BaudRate     = 115200U;             /* VELOCIDAD */
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;  /* 8 BITS DE DATOS */
    huart2.Init.StopBits     = UART_STOPBITS_1;     /* 1 BIT DE PARADA */
    huart2.Init.Parity       = UART_PARITY_NONE;    /* SIN PARIDAD */
    huart2.Init.Mode         = UART_MODE_TX_RX;     /* ENVIA Y RECIBE */
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE; /* SIN CONTROL DE FLUJO */
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;/* SOBREMUESTREO NORMAL */
    if (HAL_UART_Init(&huart2) != HAL_OK) {
        Error_Handler();                            /* SI FALLA, ME DETENGO */
    }

    /* 4. NVIC: NO HACE FALTA, EN ESTA ETAPA NO USO INTERRUPCIONES */
}

/* ENVIAR TEXTO */
/* ENVIA EL TEXTO Y ESPERA HASTA QUE SALGA COMPLETO.
   SI SE PIERDE UN MENSAJE NO ES GRAVE, POR ESO IGNORO LO QUE DEVUELVE (void) */
static void uart2_send_text(const char *text)
{
    (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text,
                            (uint16_t)strlen(text), TX_TIMEOUT_MS);
}

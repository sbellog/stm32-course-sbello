/*
 * app.c - ETAPA 3: RECEPCION POR DMA HASTA QUE LA LINEA QUEDA QUIETA (IDLE)
 * AHORA EL DMA COPIA LAS LETRAS A UN BUFFER SIN USAR LA CPU, Y LA UART ME
 * AVISA CUANDO EL QUE ENVIA HACE UNA PAUSA (IDLE) O CUANDO EL BUFFER SE LLENA.
 * EN VEZ DE UNA INTERRUPCION POR LETRA, HAY UNA POR CADA BLOQUE DE LETRAS.
 * EN ESTA ETAPA SOLO IMPRIMO CADA BLOQUE; LOS COMANDOS VUELVEN EN LA ETAPA 4.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "system.h"

#define TX_TIMEOUT_MS   100U    /* LO MAXIMO QUE ESPERO PARA ENVIAR */
#define RX_DMA_SIZE     32U     /* BUFFER PEQUENO A PROPOSITO, PARA LLENARLO FACIL EN LAS PRUEBAS */

static UART_HandleTypeDef huart2;                   /* ESTRUCTURA DE LA USART2 */
static DMA_HandleTypeDef hdma_usart2_rx;            /* ESTRUCTURA DEL DMA DE RECEPCION (static: LA HAL GUARDA SU DIRECCION) */
static uint8_t rx_dma_buf[RX_DMA_SIZE];             /* AQUI ESCRIBE EL DMA LAS LETRAS QUE LLEGAN */
static volatile bool rx_event_ready = false;        /* LA PONE EN true EL CALLBACK Y LA BORRA EL LAZO */
static volatile uint16_t rx_event_size = 0U;        /* CUANTAS LETRAS LLEGARON EN EL BLOQUE */
static volatile uint32_t rx_event_type = 0U;        /* POR QUE TERMINO EL BLOQUE (IDLE O BUFFER LLENO) */
static volatile uint32_t rx_error_count = 0U;       /* CUANTOS ERRORES HUBO */
static volatile uint32_t rx_last_error = 0U;        /* CODIGO DEL ULTIMO ERROR */

static void uart2_init(void);
static void uart2_start_rx(void);
static void uart2_send_text(const char *text);
static void print_block(uint32_t event_type, uint16_t size);
static void event_name(uint32_t event_type, char *name, size_t name_size);

/*  INICIO*/
/* CONFIGURO LA UART CON SU DMA, MANDO LA BIENVENIDA Y ARRANCO LA RECEPCION */
void app_init(void)
{
    uart2_init();
    uart2_send_text("\r\nStage 3: DMA reception, ended by IDLE.\r\n");
    uart2_start_rx();
}

/* LAZO PRINCIPAL */
/* SI EL CALLBACK AVISO QUE LLEGO UN BLOQUE, COPIO SUS DATOS Y LO IMPRIMO.
   DESPUES AVISO SI HUBO ERRORES */
void app_loop(void)
{
    static uint32_t reported_errors = 0U;   /* CUANTOS ERRORES YA AVISE */
    char msg[64];

    if (rx_event_ready) {
        uint16_t size_aux;
        uint32_t type_aux;

        __disable_irq();                    /* APAGO INTERRUPCIONES UN MOMENTO PARA QUE NADIE CAMBIE LOS DATOS MIENTRAS LOS COPIO */
        size_aux = rx_event_size;
        type_aux = rx_event_type;
        rx_event_ready = false;             /* YA LO ATENDI */
        __enable_irq();                     /* VUELVO A PRENDER LAS INTERRUPCIONES */

        print_block(type_aux, size_aux);    /* MUESTRO EL BLOQUE */
    }

    if (rx_error_count != reported_errors) {
        reported_errors = rx_error_count;
        (void)snprintf(msg, sizeof msg, "\r\n[uart error 0x%02lX, reception restarted]\r\n",
                       (unsigned long)rx_last_error);
        uart2_send_text(msg);
    }
}

/* PARTE DE INTERRUPCIONES */

/* INTERRUPCION DE LA USART2: AQUI LLEGAN EL AVISO DE IDLE Y LOS ERRORES */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);
}

/* INTERRUPCION DEL DMA1 STREAM 5: AQUI LLEGA EL AVISO DE "BUFFER LLENO".
   SIN ESTA FUNCION LA HAL NUNCA SE ENTERA DE QUE EL DMA TERMINO */
void DMA1_Stream5_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx);
}

/* CONFIGURACION DEL HARDWARE DE LA UART */
/* HAL_UART_Init() LLAMA SOLA ESTA FUNCION JUSTO ANTES DE CONFIGURAR LA UART.
   AQUI PONGO TODO LO QUE LA RODEA: RELOJES, PINES, DMA Y NVIC */
void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef gpio = {0};

    if (huart->Instance != USART2) {
        return;                             /* SOLO ME INTERESA LA USART2 */
    }

    /* 1. RELOJES: USART2, PUERTO A (PINES) Y DMA1 */
    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();            /* EL RELOJ DEL DMA VA ANTES DE CONFIGURARLO */

    /* 2. PINES PA2 (TX) Y PA3 (RX) PARA LA USART2 CON AF7 */
    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* 3. DMA DE RECEPCION: EN EL F411 LA USART2_RX ESTA CONECTADA AL DMA1, STREAM 5, CANAL 4 */
    hdma_usart2_rx.Instance                 = DMA1_Stream5;            /* STREAM 5 DEL DMA1 */
    hdma_usart2_rx.Init.Channel             = DMA_CHANNEL_4;           /* CANAL 4 */
    hdma_usart2_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;    /* DE LA UART A LA MEMORIA */
    hdma_usart2_rx.Init.PeriphInc           = DMA_PINC_DISABLE;        /* SIEMPRE LEE DEL MISMO REGISTRO DE LA UART */
    hdma_usart2_rx.Init.MemInc              = DMA_MINC_ENABLE;         /* CADA LETRA VA A LA SIGUIENTE POSICION DEL BUFFER */
    hdma_usart2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;     /* DE A UN BYTE */
    hdma_usart2_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;     /* DE A UN BYTE */
    hdma_usart2_rx.Init.Mode                = DMA_NORMAL;              /* SE DETIENE CUANDO EL BUFFER SE LLENA */
    hdma_usart2_rx.Init.Priority            = DMA_PRIORITY_HIGH;       /* PRIORIDAD ALTA */
    hdma_usart2_rx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;    /* SIN FIFO: PASA DIRECTO */
    if (HAL_DMA_Init(&hdma_usart2_rx) != HAL_OK) {
        Error_Handler();
    }
    __HAL_LINKDMA(huart, hdmarx, hdma_usart2_rx);   /* UNO LA UART CON SU DMA PARA QUE SE CONOZCAN */

    /* 4. NVIC: LA INTERRUPCION DEL DMA (BUFFER LLENO) Y LA DE LA USART2 (IDLE Y ERRORES) */
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
}

/* LA HAL LLAMA ESTA FUNCION CUANDO TERMINO UN BLOQUE (POR PAUSA O POR BUFFER LLENO).
   Size ES CUANTAS LETRAS QUEDARON EN rx_dma_buf. AVISO AL LAZO Y REARRANCO */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if (huart->Instance == USART2) {
        rx_event_size = Size;                               /* CUANTAS LETRAS */
        rx_event_type = HAL_UARTEx_GetRxEventType(huart);   /* POR QUE TERMINO */
        rx_event_ready = true;                              /* AVISO AL LAZO */
        uart2_start_rx();                                   /* EL DMA VUELVE A LLENAR EL MISMO BUFFER DESDE EL PRINCIPIO */
    }
}

/* LA HAL LLAMA ESTA FUNCION SI HAY UN ERROR. CON DMA CUALQUIER ERROR DETIENE
   LA RECEPCION, ASI QUE LO ANOTO Y LA VUELVO A ARRANCAR */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        rx_last_error = HAL_UART_GetError(huart);
        rx_error_count++;
        uart2_start_rx();
    }
}

/*FUNCIONES PRIVADAS */

/* CONFIGURACION DE LA USART2 */
/* AQUI SOLO LLENO LOS DATOS DE LA UART; LOS RELOJES, PINES, DMA Y NVIC
   LOS PONE HAL_UART_MspInit(), QUE SE LLAMA SOLA DESDE HAL_UART_Init() */
static void uart2_init(void)
{
    huart2.Instance          = USART2;
    huart2.Init.BaudRate     = 115200U;
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;
    huart2.Init.StopBits     = UART_STOPBITS_1;
    huart2.Init.Parity       = UART_PARITY_NONE;
    huart2.Init.Mode         = UART_MODE_TX_RX;
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&huart2) != HAL_OK) {
        Error_Handler();
    }
}

/* ARRANCAR LA RECEPCION */
/* EL DMA EMPIEZA A LLENAR rx_dma_buf HASTA QUE HAYA UNA PAUSA O SE LLENE.
   LA HAL TAMBIEN PRENDE EL AVISO DE "MEDIO BUFFER" (HT); LO APAGO PORQUE NO LO USO */
static void uart2_start_rx(void)
{
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart2, rx_dma_buf, RX_DMA_SIZE) == HAL_OK) {
        __HAL_DMA_DISABLE_IT(&hdma_usart2_rx, DMA_IT_HT);  /* APAGO EL AVISO DE MEDIO BUFFER */
    }
}

/* ENVIAR TEXTO*/
/* IGUAL QUE EN LA ETAPA 1: ENVIA Y ESPERA A QUE SALGA */
static void uart2_send_text(const char *text)
{
    (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text,
                            (uint16_t)strlen(text), TX_TIMEOUT_MS);
}

/*IMPRIMIR UN BLOQUE */
/* MUESTRO EL BLOQUE ASI: [TIPO tamano bytes] 'texto'.
   LO QUE NO SE PUEDE MOSTRAR (COMO EL ENTER) APARECE COMO UN PUNTO */
static void print_block(uint32_t event_type, uint16_t size)
{
    char name[5];                           /* ESPACIO PARA "IDLE" + FIN DE TEXTO */
    char text[RX_DMA_SIZE + 1U];            /* COPIA DEL BLOQUE COMO TEXTO */
    char msg[RX_DMA_SIZE + 32U];            /* EL MENSAJE COMPLETO */

    if (size > RX_DMA_SIZE) {
        size = RX_DMA_SIZE;                 /* NUNCA LEO MAS ALLA DEL BUFFER */
    }
    for (uint16_t i = 0U; i < size; i++) {
        uint8_t byte_aux = rx_dma_buf[i];
        text[i] = ((byte_aux >= 0x20U) && (byte_aux < 0x7FU)) ? (char)byte_aux : '.';   /* LETRA O PUNTO */
    }
    text[size] = '\0';                      /* FIN DE TEXTO */
    event_name(event_type, name, sizeof name);
    (void)snprintf(msg, sizeof msg, "[%s %2u bytes] '%s'\r\n",
                   name, (unsigned int)size, text);
    uart2_send_text(msg);
}

/*NOMBRE DEL EVENTO*/
/* CONVIERTO EL TIPO DE EVENTO EN UNA PALABRA CORTA PARA MOSTRARLA */
static void event_name(uint32_t event_type, char *name, size_t name_size)
{
    switch (event_type) {
    case HAL_UART_RXEVENT_IDLE:                     /* EL QUE ENVIA HIZO UNA PAUSA */
        (void)snprintf(name, name_size, "IDLE");
        break;
    case HAL_UART_RXEVENT_TC:                       /* SE LLENO EL BUFFER */
        (void)snprintf(name, name_size, "TC");
        break;
    case HAL_UART_RXEVENT_HT:                       /* MEDIO BUFFER (NO DEBERIA SALIR, LO APAGUE) */
        (void)snprintf(name, name_size, "HT");
        break;
    default:
        (void)snprintf(name, name_size, "?");
        break;
    }
}

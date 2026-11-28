/*
 * app.c - ETAPA 4 (Y 5): RECEPCION PING-PONG, ENVIO POR DMA Y COMANDOS
 * ESTE ES EL DISENO FINAL DE LA TAREA:
 *   - RECIBO CON DOS BLOQUES (A Y B) QUE SE TURNAN: MIENTRAS EL DMA LLENA UNO,
 *     YO LEO EL OTRO, ASI NUNCA SE ESCRIBE ENCIMA DE LO QUE ESTOY LEYENDO.
 *   - ENVIO TAMBIEN POR DMA, ASI EL PROGRAMA NO SE QUEDA ESPERANDO.
 *   - VUELVEN LOS COMANDOS DE LA ETAPA 2 (help, info, blink, echo).
 *   - ETAPA 5: AGREGO EL COMANDO pwm PARA EL BRILLO DEL LED EN D12.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "system.h"
#include "cmd_parser.h"
#include "commands.h"
#include "pwm.h"

#define RX_BLOCK_SIZE   32U     /* TAMANO DE CADA BLOQUE (PEQUENO PARA PROBAR QUE UN COMANDO LARGO SE PARTE) */
#define TX_BUF_SIZE     256U    /* TAMANO DE LOS BUFFERS DE ENVIO */
#define LINE_MAX_LEN    63U     /* LINEA MAS LARGA QUE ACEPTO */

/* UN BLOQUE DE RECEPCION: LAS LETRAS, CUANTAS SON Y DE QUIEN ES EN ESTE MOMENTO */
typedef struct {
    uint8_t data[RX_BLOCK_SIZE];        /* AQUI ESCRIBE EL DMA */
    volatile uint16_t size;             /* CUANTAS LETRAS LLEGARON */
    volatile bool ready;                /* true: EL BLOQUE ES MIO (DEL LAZO); false: ES DEL DMA */
} rx_block_t;

static UART_HandleTypeDef huart2;                   /* ESTRUCTURA DE LA USART2 */
static DMA_HandleTypeDef hdma_usart2_rx;            /* DMA DE RECEPCION */
static DMA_HandleTypeDef hdma_usart2_tx;            /* DMA DE ENVIO */

static rx_block_t rx_block[2];                      /* LOS DOS BLOQUES: A (0) Y B (1) */
static volatile uint8_t rx_dma_index = 0U;          /* CUAL BLOQUE ESTA LLENANDO EL DMA */
static volatile bool rx_paused = false;             /* true SI LOS DOS BLOQUES ESTABAN OCUPADOS Y SE PAUSO LA RECEPCION */
static volatile uint32_t rx_pause_count = 0U;       /* CUANTAS VECES SE PAUSO */
static volatile uint32_t rx_error_count = 0U;       /* CUANTOS ERRORES HUBO */
static volatile uint32_t rx_last_error = 0U;        /* CODIGO DEL ULTIMO ERROR */

static uint8_t tx_fill[TX_BUF_SIZE];                /* AQUI VOY JUNTANDO EL TEXTO QUE QUIERO ENVIAR */
static uint16_t tx_fill_len = 0U;                   /* CUANTAS LETRAS HAY ESPERANDO */
static uint8_t tx_dma_buf[TX_BUF_SIZE];             /* DE AQUI LEE EL DMA MIENTRAS ENVIA (NADIE LO TOCA EN ESE TIEMPO) */
static volatile bool tx_busy = false;               /* true MIENTRAS EL DMA ESTA ENVIANDO */

static char line[LINE_MAX_LEN + 1U];                /* LA LINEA QUE SE ESTA ESCRIBIENDO */
static uint16_t line_len = 0U;                      /* CUANTAS LETRAS TIENE */
static bool line_too_long = false;                  /* true SI SE PASO DE 63 LETRAS */

static void uart2_init(void);
static void uart2_start_rx(void);
static void uart2_send_bytes(const uint8_t *data, uint16_t length);
static void uart2_send_text(const char *text);
static void uart2_flush(void);
static void line_add_byte(uint8_t new_byte);
static void line_execute(void);

/* INICIO*/
/* CONFIGURO LA UART Y SUS DOS DMA, ARRANCO EL PWM, PREPARO LA BIENVENIDA
   Y EMPIEZO A RECIBIR */
void app_init(void)
{
    uart2_init();
    pwm_init();                     /* ETAPA 5: PWM EN D12, EMPIEZA EN 0 % (APAGADO) */
    uart2_send_text("\r\nStage 4: ping-pong reception.\r\n> ");
    uart2_start_rx();
}

/* LAZO PRINCIPAL */
/* 1. SI EL DMA YA LLENO EL SIGUIENTE BLOQUE, LO LEO Y LO DEVUELVO.
   2. AVISO ERRORES Y PAUSAS.
   3. ENVIO EL TEXTO QUE ESTE ESPERANDO */
void app_loop(void)
{
    static uint8_t read_index = 0U;         /* CUAL BLOQUE ME TOCA LEER */
    static uint32_t reported_errors = 0U;   /* CUANTOS ERRORES YA AVISE */
    static uint32_t reported_pauses = 0U;   /* CUANTAS PAUSAS YA AVISE */
    char msg[64];

    /* 1. LEO EL BLOQUE SI YA ESTA LISTO */
    if (rx_block[read_index].ready) {
        bool restart_aux;

        for (uint16_t i = 0U; i < rx_block[read_index].size; i++) {
            line_add_byte(rx_block[read_index].data[i]);    /* CADA LETRA VA A LA LINEA */
        }

        __disable_irq();                            /* APAGO INTERRUPCIONES UN MOMENTO PARA DEVOLVER EL BLOQUE SIN QUE ME INTERRUMPAN */
        rx_block[read_index].ready = false;         /* EL BLOQUE VUELVE A SER DEL DMA */
        restart_aux = rx_paused;                    /* GUARDO SI LA RECEPCION ESTABA PAUSADA */
        rx_paused = false;
        __enable_irq();

        if (restart_aux) {
            rx_dma_index = read_index;              /* LA RECEPCION ESPERABA ESTE BLOQUE: SE LO DOY */
            uart2_start_rx();
        }
        read_index = (uint8_t)(1U - read_index);    /* LOS BLOQUES SE TURNAN: A, B, A, B... */
    }

    /* 2. AVISO LO QUE PASO EN LAS INTERRUPCIONES */
    if (rx_error_count != reported_errors) {
        reported_errors = rx_error_count;
        (void)snprintf(msg, sizeof msg, "\r\n[uart error 0x%02lX, reception restarted]\r\n",
                       (unsigned long)rx_last_error);
        uart2_send_text(msg);
    }
    if (rx_pause_count != reported_pauses) {
        reported_pauses = rx_pause_count;
        uart2_send_text("\r\n[reception paused: both blocks busy, data lost]\r\n");
    }

    /* 3. ENVIO EL TEXTO QUE ESTA ESPERANDO */
    uart2_flush();
}

/* PARTE DE INTERRUPCIONES */

/* INTERRUPCION DE LA USART2: IDLE, ERRORES Y FIN DE UN ENVIO */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);
}

/* INTERRUPCION DEL DMA1 STREAM 5: EL DMA DE RECEPCION (BLOQUE LLENO Y ERRORES) */
void DMA1_Stream5_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx);
}

/* INTERRUPCION DEL DMA1 STREAM 6: EL DMA DE ENVIO AVISA COMO VA */
void DMA1_Stream6_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_tx);
}

/*CONFIGURACION DEL HARDWARE DE LA UART */
/* HAL_UART_Init() LA LLAMA SOLA. AQUI VAN RELOJES, PINES, LOS DOS DMA Y EL NVIC */
void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef gpio = {0};

    if (huart->Instance != USART2) {
        return;                             /* SOLO ME INTERESA LA USART2 */
    }

    /* 1. RELOJES: USART2, PUERTO A Y DMA1 */
    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();

    /* 2. PINES PA2 (TX) Y PA3 (RX) PARA LA USART2 CON AF7 */
    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* 3. DMA DE RECEPCION: DMA1, STREAM 5, CANAL 4 (USART2_RX) */
    hdma_usart2_rx.Instance                 = DMA1_Stream5;
    hdma_usart2_rx.Init.Channel             = DMA_CHANNEL_4;
    hdma_usart2_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;    /* DE LA UART A LA MEMORIA */
    hdma_usart2_rx.Init.PeriphInc           = DMA_PINC_DISABLE;        /* SIEMPRE EL MISMO REGISTRO DE LA UART */
    hdma_usart2_rx.Init.MemInc              = DMA_MINC_ENABLE;         /* AVANZA EN EL BLOQUE */
    hdma_usart2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart2_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma_usart2_rx.Init.Mode                = DMA_NORMAL;              /* SE DETIENE CUANDO EL BLOQUE SE LLENA */
    hdma_usart2_rx.Init.Priority            = DMA_PRIORITY_HIGH;       /* RECIBIR ES MAS URGENTE QUE ENVIAR */
    hdma_usart2_rx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&hdma_usart2_rx) != HAL_OK) {
        Error_Handler();
    }
    __HAL_LINKDMA(huart, hdmarx, hdma_usart2_rx);   /* UNO LA UART CON SU DMA DE RECEPCION */

    /* 3b. DMA DE ENVIO: DMA1, STREAM 6, CANAL 4 (USART2_TX) */
    hdma_usart2_tx.Instance                 = DMA1_Stream6;
    hdma_usart2_tx.Init.Channel             = DMA_CHANNEL_4;
    hdma_usart2_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;    /* DE LA MEMORIA A LA UART */
    hdma_usart2_tx.Init.PeriphInc           = DMA_PINC_DISABLE;        /* SIEMPRE EL MISMO REGISTRO DE LA UART */
    hdma_usart2_tx.Init.MemInc              = DMA_MINC_ENABLE;         /* AVANZA EN EL TEXTO */
    hdma_usart2_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart2_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma_usart2_tx.Init.Mode                = DMA_NORMAL;
    hdma_usart2_tx.Init.Priority            = DMA_PRIORITY_LOW;        /* ENVIAR PUEDE ESPERAR UN POCO */
    hdma_usart2_tx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&hdma_usart2_tx) != HAL_OK) {
        Error_Handler();
    }
    __HAL_LINKDMA(huart, hdmatx, hdma_usart2_tx);   /* UNO LA UART CON SU DMA DE ENVIO (SIN ESTO SE TRABA AL ENVIAR) */

    /* 4. NVIC: LOS DOS DMA Y LA USART2 */
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
    HAL_NVIC_SetPriority(DMA1_Stream6_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream6_IRQn);
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
}

/* LLEGO UN BLOQUE */
/* LA HAL LA LLAMA CUANDO UN BLOQUE TERMINO (POR PAUSA O PORQUE SE LLENO).
   LE ENTREGO ESE BLOQUE AL LAZO Y, SI EL OTRO ESTA LIBRE, SIGO RECIBIENDO EN EL */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if ((huart->Instance == USART2) &&
        (HAL_UARTEx_GetRxEventType(huart) != HAL_UART_RXEVENT_HT)) {   /* IGNORO EL AVISO DE MEDIO BLOQUE */
        uint8_t filled_index = rx_dma_index;                    /* EL BLOQUE QUE SE ACABA DE LLENAR */
        uint8_t other_index = (uint8_t)(1U - filled_index);     /* EL OTRO BLOQUE */

        rx_block[filled_index].size = Size;                     /* CUANTAS LETRAS TIENE */
        rx_block[filled_index].ready = true;                    /* DESDE AHORA ES DEL LAZO */
        if (!rx_block[other_index].ready) {
            rx_dma_index = other_index;                         /* EL OTRO ESTA LIBRE: SIGO RECIBIENDO AHI */
            uart2_start_rx();
        } else {
            rx_paused = true;                                   /* LOS DOS OCUPADOS: PAUSO, EL LAZO REARRANCA DESPUES */
            rx_pause_count++;
        }
    }
}

/* TERMINO UN ENVIO */
/* LA HAL LA LLAMA CUANDO LA ULTIMA LETRA SALIO POR LA UART.
   QUEDA LIBRE PARA QUE uart2_flush() ENVIE LO SIGUIENTE */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        tx_busy = false;
    }
}

/* ERRORES */
/* LA HAL LA LLAMA SI LA UART O UNO DE SUS DMA TIENE UN ERROR.
   LO ANOTO Y REARRANCO LA RECEPCION (SI NO ESTABA PAUSADA) */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        rx_last_error = HAL_UART_GetError(huart);
        rx_error_count++;
        if (huart->gState == HAL_UART_STATE_READY) {
            tx_busy = false;                        /* SI EL ERROR FUE AL ENVIAR, EL ENVIO TAMBIEN TERMINO */
        }
        if (!rx_paused) {
            uart2_start_rx();                       /* CUALQUIER ERROR DETIENE LA RECEPCION: LA REARRANCO */
        }
    }
}

/*FUNCIONES PRIVADAS */

/* CONFIGURACION DE LA USART2 */
/* LLENO LOS DATOS DE LA UART; EL RESTO LO HACE HAL_UART_MspInit() */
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
/* EL DMA EMPIEZA A LLENAR EL BLOQUE rx_dma_index HASTA UNA PAUSA O HASTA LLENARLO.
   APAGO EL AVISO DE MEDIO BLOQUE (HT) PORQUE NO LO USO */
static void uart2_start_rx(void)
{
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart2, rx_block[rx_dma_index].data,
                                     RX_BLOCK_SIZE) == HAL_OK) {
        __HAL_DMA_DISABLE_IT(&hdma_usart2_rx, DMA_IT_HT);
    }
}

/* AGREGAR BYTES PARA ENVIAR */
/* GUARDO LOS BYTES EN tx_fill Y VUELVO DE INMEDIATO (NO ESPERO).
   SI NO CABEN, NO GUARDO NADA DE ESE PEDAZO */
static void uart2_send_bytes(const uint8_t *data, uint16_t length)
{
    if (length > (TX_BUF_SIZE - tx_fill_len)) {
        return;                                                 /* NO CABE: LO DESCARTO */
    }
    memcpy(&tx_fill[tx_fill_len], data, length);                /* COPIO AL FINAL DE LO QUE YA HABIA */
    tx_fill_len = (uint16_t)(tx_fill_len + length);             /* AHORA HAY MAS LETRAS ESPERANDO */
}

/*AGREGAR TEXTO PARA ENVIAR */
/* LO MISMO DE ARRIBA PERO CON UN TEXTO (CALCULO SU LARGO CON strlen) */
static void uart2_send_text(const char *text)
{
    uart2_send_bytes((const uint8_t *)text, (uint16_t)strlen(text));
}

/* ENVIAR LO QUE ESTA ESPERANDO */
/* SE LLAMA AL FINAL DE CADA VUELTA DEL LAZO. SI EL DMA ESTA LIBRE Y HAY TEXTO,
   LO COPIO A tx_dma_buf Y ARRANCO EL DMA. ASI PUEDO SEGUIR JUNTANDO TEXTO
   EN tx_fill MIENTRAS EL DMA ENVIA */
static void uart2_flush(void)
{
    if ((!tx_busy) && (tx_fill_len > 0U)) {
        memcpy(tx_dma_buf, tx_fill, tx_fill_len);           /* PASO EL TEXTO AL BUFFER DEL DMA */
        tx_busy = true;                                     /* LO MARCO ANTES, PORQUE EL DMA PUEDE TERMINAR MUY RAPIDO */
        if (HAL_UART_Transmit_DMA(&huart2, tx_dma_buf, tx_fill_len) == HAL_OK) {
            tx_fill_len = 0U;                               /* YA SALIO: tx_fill QUEDA VACIO */
        } else {
            tx_busy = false;                                /* NO ARRANCO: LO INTENTO EN LA SIGUIENTE VUELTA */
        }
    }
}

/* ARMAR LA LINEA*/
/* IGUAL QUE EN LA ETAPA 2, PERO EL ECO AHORA VA POR uart2_send_bytes() (SIN ESPERAR).
   CUANDO LLEGA ENTER (\r, \n O \r\n) EJECUTO LA LINEA */
static void line_add_byte(uint8_t new_byte)
{
    static uint8_t previous_byte = 0U;              /* LA LETRA ANTERIOR */

    if ((new_byte == '\n') && (previous_byte == '\r')) {
        previous_byte = new_byte;
        return;                                     /* SEGUNDA MITAD DE "\r\n": YA LA ATENDI */
    }
    previous_byte = new_byte;

    if ((new_byte == '\r') || (new_byte == '\n')) { /* LLEGO ENTER */
        uart2_send_text("\r\n");
        line_execute();
        uart2_send_text("> ");
    } else if (line_len < LINE_MAX_LEN) {           /* TODAVIA CABE */
        line[line_len] = (char)new_byte;
        line_len++;
        uart2_send_bytes(&new_byte, 1U);            /* ECO: DEVUELVO LA LETRA PARA QUE SE VEA */
    } else {
        line_too_long = true;                       /* YA NO CABE: LA LINEA NO SIRVE */
    }
}

/* EJECUTAR LA LINEA */
/* LE PONGO FIN DE TEXTO, LA SEPARO, EJECUTO EL COMANDO Y PREPARO LA RESPUESTA.
   AL FINAL VACIO LA LINEA */
static void line_execute(void)
{
    cmd_t cmd;                                      /* EL COMANDO SEPARADO */
    char reply[96];                                 /* LA RESPUESTA */

    if (line_too_long) {
        uart2_send_text("error: line too long\r\n");
    } else {
        line[line_len] = '\0';                      /* FIN DE TEXTO */
        if (cmd_parse(line, &cmd)) {                /* SI LA LINEA NO ESTABA VACIA */
            commands_execute(&cmd, reply, sizeof reply);
            uart2_send_text(reply);
            uart2_send_text("\r\n");
        }
    }
    line_len = 0U;                                  /* VACIO LA LINEA */
    line_too_long = false;
}

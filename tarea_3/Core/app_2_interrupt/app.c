/*
 * app.c - ETAPA 2: RECEPCION POR INTERRUPCION + PRIMEROS COMANDOS
 * CADA LETRA QUE LLEGA GENERA UNA INTERRUPCION, Y LA GUARDO EN UN BUFFER
 * CIRCULAR. EL LAZO PRINCIPAL VA SACANDO LAS LETRAS, ARMA LA LINEA
 * Y CUANDO LLEGA ENTER EJECUTA EL COMANDO (help, info, blink, echo).
 * ASI YA NO SE PIERDEN LETRAS AUNQUE EL LAZO ESTE OCUPADO.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "app.h"
#include "system.h"
#include "cmd_parser.h"
#include "commands.h"

#define TX_TIMEOUT_MS   100U    /* LO MAXIMO QUE ESPERA PARA ENVIAR */
#define RX_RING_SIZE    64U     /* TAMANO DEL ANILLO (TIENE QUE SER POTENCIA DE 2) */
#define LINE_MAX_LEN    63U     /* LINEA MAS LARGA QUE ACEPTA */

static UART_HandleTypeDef huart2;                   /* ESTRUCTURA DE LA USART2 */
static uint8_t rx_byte;                             /* AQUI DEJA LA HAL CADA LETRA QUE LLEGA */
static uint8_t rx_ring[RX_RING_SIZE];               /* EL ANILLO DONDE GUARDO LAS LETRAS */
static volatile uint16_t rx_head = 0U;              /* DONDE ESCRIBE LA INTERRUPCION (SOLO ELLA LO CAMBIA) */
static volatile uint16_t rx_tail = 0U;              /* DONDE LEE EL LAZO (SOLO EL LAZO LO CAMBIA) */
static volatile uint32_t rx_error_count = 0U;       /* CUANTOS ERRORES DE RECEPCION HUBO */
static volatile uint32_t rx_last_error = 0U;        /* CODIGO DEL ULTIMO ERROR */

static char line[LINE_MAX_LEN + 1U];                /* LA LINEA QUE SE ESTA ESCRIBIENDO (+1 PARA EL FIN DE TEXTO) */
static uint16_t line_len = 0U;                      /* CUANTAS LETRAS TIENE */
static bool line_too_long = false;                  /* true SI ESCRIBIERON MAS DE 63 LETRAS */

static void uart2_init(void);
static void uart2_start_rx(void);
static void uart2_send_text(const char *text);
static void rx_ring_put(uint8_t byte_to_put);
static bool rx_ring_get(uint8_t *byte_to_get);
static void line_add_byte(uint8_t new_byte);
static void line_execute(void);

/* INICIO  */
/* CONFIGURO LA UART, MANDO EL MENSAJE DE BIENVENIDA Y PIDO LA PRIMERA LETRA */
void app_init(void)
{
    uart2_init();
    uart2_send_text("\r\nStage 2: interrupt reception.\r\n> ");
    uart2_start_rx();
}

/*  LAZO PRINCIPAL */
/* SACO DEL ANILLO TODAS LAS LETRAS QUE GUARDO LA INTERRUPCION Y LAS VOY
   AGREGANDO A LA LINEA. DESPUES AVISO SI HUBO ALGUN ERROR */
void app_loop(void)
{
    static uint32_t reported_errors = 0U;   /* CUANTOS ERRORES YA AVISE */
    uint8_t byte_aux;                       /* LETRA QUE SACO DEL ANILLO */
    char msg[64];

    /* 1. VACIO EL ANILLO: CADA LETRA VA A LA LINEA */
    while (rx_ring_get(&byte_aux)) {
        line_add_byte(byte_aux);
    }

    /* 2. SI HUBO ERRORES NUEVOS, LOS AVISO POR LA TERMINAL */
    if (rx_error_count != reported_errors) {
        reported_errors = rx_error_count;
        (void)snprintf(msg, sizeof msg, "\r\n[uart error 0x%02lX, reception restarted]\r\n",
                       (unsigned long)rx_last_error);
        uart2_send_text(msg);
    }
}

/* PARTE DE INTERRUPCIONES */

/* INTERRUPCION DE LA USART2: EL NOMBRE TIENE QUE SER EXACTO (TABLA DE VECTORES).
   SOLO LE PASO EL EVENTO A LA HAL, ELLA REVISA QUE PASO */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);
}

/* LA HAL LLAMA ESTA FUNCION CUANDO LLEGO LA LETRA QUE PEDI.
   LA HAL TRAE UNA VERSION VACIA (__weak) Y ESTA LA REEMPLAZA.
   GUARDO LA LETRA EN EL ANILLO Y PIDO LA SIGUIENTE */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        rx_ring_put(rx_byte);               /* GUARDO LA LETRA */
        uart2_start_rx();                   /* PIDO LA SIGUIENTE, SI NO, NO LLEGA MAS NADA */
    }
}

/* LA HAL LLAMA ESTA FUNCION SI LA UART TUVO UN ERROR (POR EJEMPLO UNA LETRA PERDIDA).
   ANOTO EL ERROR Y VUELVO A ARRANCAR LA RECEPCION PARA QUE NO SE QUEDE SORDA */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        rx_last_error = HAL_UART_GetError(huart);   /* QUE ERROR FUE */
        rx_error_count++;                           /* CUENTO UN ERROR MAS */
        uart2_start_rx();                           /* REARRANCO LA RECEPCION */
    }
}

/* FUNCIONES PRIVADAS */

/* CONFIGURACION DE LA USART2 */
/* LOS PASOS 1 A 3 SON IGUALES A LA ETAPA 1; EL PASO 4 (NVIC) ES NUEVO */
static void uart2_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    /* 1. RELOJES: USART2 Y PUERTO A */
    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    /* 2. PINES PA2 (TX) Y PA3 (RX) PARA LA USART2 CON AF7 */
    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* 3. LA UART: 115200 8N1 */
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

    /* 4. NVIC: ACEPTO LA INTERRUPCION DE LA USART2 CON PRIORIDAD 2,
          MAS IMPORTANTE QUE LA DEL LED (3) PARA NO PERDER LETRAS */
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
}
/* PEDIR UNA LETRA  */
/* LE PIDO A LA HAL QUE RECIBA UNA LETRA POR INTERRUPCION. VUELVE DE INMEDIATO;
   LA LETRA LLEGA DESPUES A HAL_UART_RxCpltCallback() */
static void uart2_start_rx(void)
{
    /* SI DEVUELVE HAL_BUSY NO PASA NADA: LA RECEPCION YA ESTABA ANDANDO */
    (void)HAL_UART_Receive_IT(&huart2, &rx_byte, 1U);
}

/* ENVIAR TEXTO*/
/* IGUAL QUE EN LA ETAPA 1: ENVIA Y ESPERA A QUE SALGA */
static void uart2_send_text(const char *text)
{
    (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text,
                            (uint16_t)strlen(text), TX_TIMEOUT_MS);
}

/* GUARDAR EN EL ANILLO */
/* SOLO LA LLAMA LA INTERRUPCION. SI EL ANILLO ESTA LLENO, LA LETRA SE PIERDE */
static void rx_ring_put(uint8_t byte_to_put)
{
    uint16_t next = (uint16_t)((rx_head + 1U) & (RX_RING_SIZE - 1U));  /* SIGUIENTE POSICION; EL & HACE QUE VUELVA A 0 AL LLEGAR AL FINAL */

    if (next != rx_tail) {                  /* SI NO ESTA LLENO */
        rx_ring[rx_head] = byte_to_put;     /* GUARDO LA LETRA */
        rx_head = next;                     /* AVANZO */
    }
}

/* SACAR DEL ANILLO */
/* SOLO LA LLAMA EL LAZO. DEVUELVE false SI NO HAY LETRAS */
static bool rx_ring_get(uint8_t *byte_to_get)
{
    if (rx_tail == rx_head) {
        return false;                       /* ANILLO VACIO */
    }
    *byte_to_get = rx_ring[rx_tail];        /* SACO LA LETRA MAS VIEJA */
    rx_tail = (uint16_t)((rx_tail + 1U) & (RX_RING_SIZE - 1U));   /* AVANZO, VOLVIENDO A 0 AL FINAL */
    return true;
}

/* ARMAR LA LINEA */
/* AGREGO LA LETRA A LA LINEA Y LA DEVUELVO A LA TERMINAL (ECO) PARA QUE SE VEA.
   CUANDO LLEGA ENTER (\r, \n O \r\n) EJECUTO LA LINEA */
static void line_add_byte(uint8_t new_byte)
{
    static uint8_t previous_byte = 0U;      /* LA LETRA ANTERIOR */

    if ((new_byte == '\n') && (previous_byte == '\r')) {
        previous_byte = new_byte;
        return;                             /* ES LA SEGUNDA MITAD DE "\r\n": YA LA ATENDI */
    }
    previous_byte = new_byte;

    if ((new_byte == '\r') || (new_byte == '\n')) {     /* LLEGO ENTER */
        uart2_send_text("\r\n");            /* BAJO DE LINEA */
        line_execute();                     /* EJECUTO EL COMANDO */
        uart2_send_text("> ");              /* MUESTRO EL SIGNO PARA EL SIGUIENTE */
    } else if (line_len < LINE_MAX_LEN) {   /* TODAVIA CABE */
        line[line_len] = (char)new_byte;    /* GUARDO LA LETRA */
        line_len++;
        (void)HAL_UART_Transmit(&huart2, &new_byte, 1U, TX_TIMEOUT_MS);     /* ECO: LA DEVUELVO */
    } else {
        line_too_long = true;               /* YA NO CABE: SIGO LEYENDO PERO LA LINEA NO SIRVE */
    }
}

/* EJECUTAR LA LINEA  */
/* LE PONGO FIN DE TEXTO, LA SEPARO EN PALABRAS, EJECUTO EL COMANDO
   Y ENVIO LA RESPUESTA. AL FINAL VACIO LA LINEA PARA LA SIGUIENTE */
static void line_execute(void)
{
    cmd_t cmd;                              /* AQUI QUEDA EL COMANDO SEPARADO */
    char reply[96];                         /* AQUI QUEDA LA RESPUESTA */

    if (line_too_long) {
        uart2_send_text("error: line too long\r\n");
    } else {
        line[line_len] = '\0';              /* FIN DE TEXTO PARA QUE SEA UN STRING DE C */
        if (cmd_parse(line, &cmd)) {        /* SI LA LINEA NO ESTABA VACIA */
            commands_execute(&cmd, reply, sizeof reply);    /* EJECUTO Y ARMO LA RESPUESTA */
            uart2_send_text(reply);         /* ENVIO LA RESPUESTA */
            uart2_send_text("\r\n");
        }
    }
    line_len = 0U;                          /* VACIO LA LINEA */
    line_too_long = false;
}

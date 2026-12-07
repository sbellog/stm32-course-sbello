/*
 ==============================================================================
 serial.c - COMUNICACION SERIAL POR LA USART2 (TERMINAL COOLTERM)
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Envia y recibe texto por la USART2, que llega al computador por el USB del
   ST-LINK (/dev/ttyACM0). Formato 115200 8N1: 115200 bits por segundo, 8 bits
   de datos, sin paridad, 1 bit de parada. Cada byte viaja asi:
     reposo (1) | start (0) | b0 b1 b2 b3 b4 b5 b6 b7 | stop (1)

 RECEPCION: DMA + IDLE
   El DMA1 Stream5 (canal 4) copia cada byte que llega al registro USART2_DR
   hacia rx_dma_buf, sin usar la CPU. Cuando la linea RX se queda quieta un
   tiempo de un caracter, la USART pone IDLE = 1 en USART2_SR y la HAL llama
   HAL_UARTEx_RxEventCallback con la cantidad de bytes que llegaron.
   El callback los pega en line_build hasta que llega un Enter (\r o \n);
   entonces copia la linea a line_ready y levanta line_ready_flag.
   La FSM (get_next_event en app.c) llama serial_get_line(): si hay linea,
   eso es el evento EV_COMMAND.

 TRANSMISION
   serial_send() es bloqueante: la CPU espera a que TXE = 1 para escribir cada
   byte en USART2_DR (con un tiempo maximo de 100 ms).

 PERIFERICOS Y REGISTROS
   RCC_APB1ENR (USART2EN), RCC_AHB1ENR (GPIOAEN, DMA1EN).
   PA2 = TX, PA3 = RX: MODER = 10 (alterna), AFRL = AF7, PUPDR = pull-up.
   USART2_BRR : 50 MHz / (16 x 115200) = 27.13 -> mantisa 27, fraccion 2.
   USART2_CR1 : UE (prende la USART), M (8 bits), PCE (sin paridad), TE, RE,
                IDLEIE (interrupcion de IDLE). USART2_CR2: STOP = 1 bit.
   USART2_CR3 : DMAR (pedir DMA en recepcion), EIE (errores).
   USART2_SR  : RXNE, TXE, TC, IDLE, ORE (overrun).
   DMA1_Stream5: CR (canal, direccion, MINC, prioridad), NDTR (cantidad),
                 PAR (direccion de USART2_DR), M0AR (direccion de rx_dma_buf).
   NVIC: USART2_IRQn y DMA1_Stream5_IRQn con prioridad 2.
 ==============================================================================
*/
#include <string.h>            /* PARA strlen(), strncpy() Y memcpy() */
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "serial.h"            /* MIS FUNCIONES PUBLICAS DE LA UART */
#include "system.h"            /* PARA USAR Error_Handler() */

#define TX_TIMEOUT_MS   100U                                 /* TIEMPO MAXIMO QUE ESPERA serial_send() POR CADA ENVIO */
#define RX_DMA_SIZE     32U                                  /* TAMANO DEL BUFFER DONDE ESCRIBE EL DMA (VALOR INICIAL DE DMA1_S5NDTR) */

UART_HandleTypeDef huart2;                                   /* HANDLE DE LA USART2 (GLOBAL: LO USA EL VECTOR EN stm32f4xx_it.c) */
DMA_HandleTypeDef hdma_usart2_rx;                            /* HANDLE DEL DMA1 STREAM 5 (GLOBAL: LO USA EL VECTOR) */
static uint8_t rx_dma_buf[RX_DMA_SIZE];                      /* AQUI ESCRIBE EL DMA LOS BYTES QUE LLEGAN (DIRECCION EN DMA1_S5M0AR) */
static char line_build[SERIAL_LINE_SIZE];                    /* LA LINEA QUE SE VA ARMANDO LETRA POR LETRA */
static volatile uint32_t line_build_len = 0U;                /* CUANTAS LETRAS LLEVA (volatile: LA CAMBIA EL CALLBACK) */
static char line_ready[SERIAL_LINE_SIZE];                    /* ULTIMA LINEA COMPLETA, LISTA PARA LA FSM */
static volatile bool line_ready_flag = false;                /* BANDERA: LA PONE EL CALLBACK Y LA BORRA serial_get_line() */

static void serial_start_rx(void);                           /* PRIVADA: ARRANCA LA RECEPCION POR DMA HASTA IDLE */
static void serial_add_byte(uint8_t byte_aux);               /* PRIVADA: AGREGA UN BYTE A LA LINEA */

/* ================= CONFIGURACION ================= */
/* AQUI SOLO LLENO LOS DATOS DE LA UART; RELOJES, PINES, DMA Y NVIC
   LOS PONE HAL_UART_MspInit(), QUE SE LLAMA SOLA DESDE HAL_UART_Init() */
/* ---------------------------------------------------------------------------
 * serial_init()
 * QUE HACE : Configura la USART2 a 115200 8N1 y la deja recibiendo.
 * COMO     : Llena el handle (baudios, 8 bits, sin paridad, 1 stop, TX y RX);
 *            HAL_UART_Init llama HAL_UART_MspInit para relojes, pines, DMA y NVIC;
 *            al final arma la recepcion con serial_start_rx().
 * LA LLAMA : app_init(), lo primero, para poder avisar errores.
 * --------------------------------------------------------------------------- */
void serial_init(void)                                      /* CONFIGURA LA USART2 */
{
    huart2.Instance          = USART2;                       /* EL HANDLE APUNTA A LOS REGISTROS DE LA USART2 (BASE 0x40004400, BUS APB1) */
    huart2.Init.BaudRate     = 115200U;                      /* USART2_BRR = 50 MHz / (16 x 115200) = 27.13 -> 115200 BITS POR SEGUNDO */
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;           /* USART2_CR1, BIT M = 0: 8 BITS DE DATOS */
    huart2.Init.StopBits     = UART_STOPBITS_1;              /* USART2_CR2, BITS STOP = 00: 1 BIT DE PARADA */
    huart2.Init.Parity       = UART_PARITY_NONE;             /* USART2_CR1, BIT PCE = 0: SIN PARIDAD -> 8N1 */
    huart2.Init.Mode         = UART_MODE_TX_RX;              /* USART2_CR1, BITS TE = 1 Y RE = 1: TRANSMISOR Y RECEPTOR PRENDIDOS */
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;          /* USART2_CR3, BITS RTSE = CTSE = 0: SIN CONTROL DE FLUJO POR HARDWARE */
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;         /* USART2_CR1, BIT OVER8 = 0: 16 MUESTRAS POR BIT, MAS TOLERANTE AL RUIDO */
    if (HAL_UART_Init(&huart2) != HAL_OK) {                  /* LA HAL LLAMA HAL_UART_MspInit, ESCRIBE BRR, CR1, CR2, CR3 Y PONE UE = 1 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    serial_start_rx();                                       /* DEJO EL DMA ESPERANDO BYTES */
}

/* ================= ENVIAR TEXTO ================= */
/* ENVIO BLOQUEANTE: LA CPU ESPERA A QUE SALGA EL ULTIMO BYTE */
/* ---------------------------------------------------------------------------
 * serial_send()
 * QUE HACE : Envia un texto por la USART2 hacia CoolTerm.
 * COMO     : HAL_UART_Transmit escribe byte por byte en USART2_DR esperando TXE
 *            (bloqueante, maximo 100 ms).
 * LA LLAMA : Todos los comandos, mensajes de arranque y el stream.
 * --------------------------------------------------------------------------- */
void serial_send(const char *text)                          /* ENVIA UN TEXTO POR LA USART2 */
{
    (void)HAL_UART_Transmit(&huart2, (const uint8_t *)text,  /* LA HAL ESPERA TXE = 1 Y ESCRIBE CADA BYTE EN USART2_DR... */
                            (uint16_t)strlen(text), TX_TIMEOUT_MS);  /* ...strlen BYTES, ESPERANDO COMO MAXIMO 100 ms (AL FINAL ESPERA TC = 1) */
}

/* ================= LEER UNA LINEA ================= */
/* SI HAY UNA LINEA LISTA LA COPIO (CON LAS INTERRUPCIONES APAGADAS UN MOMENTO
   PARA QUE EL CALLBACK NO LA CAMBIE MIENTRAS LA COPIO) */
/* ---------------------------------------------------------------------------
 * serial_get_line()
 * QUE HACE : Entrega la ultima linea completa que llego, si hay una.
 * COMO     : Si line_ready_flag esta arriba, copia la linea con las interrupciones
 *            apagadas un instante y baja la bandera.
 * LA LLAMA : get_next_event() (app.c): si devuelve true es el evento EV_COMMAND.
 * --------------------------------------------------------------------------- */
bool serial_get_line(char *line, size_t size)               /* ENTREGA LA LINEA RECIBIDA, SI HAY */
{
    if ((!line_ready_flag) || (size == 0U)) {                /* NO HAY LINEA LISTA O NO HAY ESPACIO? */
        return false;                                        /* NO HAY EVENTO */
    }
    __disable_irq();                                         /* CPSID i: APAGO LAS INTERRUPCIONES UN INSTANTE (EL CALLBACK NO PUEDE CAMBIAR LA LINEA) */
    (void)strncpy(line, line_ready, size - 1U);              /* COPIO LA LINEA SIN PASARME DEL TAMANO */
    line[size - 1U] = '\0';                                  /* ME ASEGURO DE QUE TERMINE EN '\0' */
    line_ready_flag = false;                                 /* BAJO LA BANDERA: ESA LINEA YA SE ATENDIO */
    __enable_irq();                                          /* CPSIE i: VUELVO A PRENDER LAS INTERRUPCIONES */
    return true;                                             /* HABIA LINEA: ESTO SE CONVIERTE EN EL EVENTO EV_COMMAND */
}

/* ================= INTERRUPCIONES ================= */
/* LOS VECTORES USART2_IRQHandler Y DMA1_Stream5_IRQHandler ESTAN EN stm32f4xx_it.c */

/* HAL_UART_Init() LLAMA SOLA ESTA FUNCION: RELOJES, PINES, DMA Y NVIC */
/* ---------------------------------------------------------------------------
 * HAL_UART_MspInit()
 * QUE HACE : Prepara todo lo que la USART2 necesita alrededor: relojes, pines, DMA
 *            y NVIC.
 * COMO     : Prende relojes de USART2, GPIOA y DMA1; PA2/PA3 en AF7 con pull-up;
 *            configura el DMA1 Stream5 canal 4 (periferico a memoria, bytes, modo
 *            normal); habilita USART2_IRQn y DMA1_Stream5_IRQn.
 * LA LLAMA : La HAL, sola, desde HAL_UART_Init().
 * --------------------------------------------------------------------------- */
void HAL_UART_MspInit(UART_HandleTypeDef *huart)            /* CONFIGURA RELOJES, PINES, DMA Y NVIC DE LA UART */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA LOS PINES, TODO EN CERO */

    if (huart->Instance != USART2) {                         /* ESTA FUNCION LA COMPARTEN TODAS LAS UART: REVISO QUE SEA LA USART2 */
        return;                                              /* SI NO ES, NO HAGO NADA */
    }

    /* 1. RELOJES: USART2, PUERTO A Y DMA1 */
    __HAL_RCC_USART2_CLK_ENABLE();                           /* RCC_APB1ENR, BIT USART2EN = 1: RELOJ DE LA USART2 */
    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: RELOJ DEL PUERTO A */
    __HAL_RCC_DMA1_CLK_ENABLE();                             /* RCC_AHB1ENR, BIT DMA1EN = 1: RELOJ DEL DMA1 */

    /* 2. PA2 (TX) Y PA3 (RX) CON AF7 */
    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3;                /* PA2 = TX (SALE HACIA EL ST-LINK), PA3 = RX (ENTRA DESDE EL ST-LINK) */
    gpio.Mode      = GPIO_MODE_AF_PP;                        /* GPIOA_MODER = 10 (FUNCION ALTERNA) Y OTYPER = 0 (PUSH-PULL) */
    gpio.Pull      = GPIO_PULLUP;                            /* GPIOA_PUPDR = 01 (PULL-UP): LA LINEA UART EN REPOSO ESTA EN 1 */
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;                   /* GPIOA_OSPEEDR = 10 (ALTA): FLANCOS RAPIDOS */
    gpio.Alternate = GPIO_AF7_USART2;                        /* GPIOA_AFRL = 0111 (AF7): EL PIN LO MANEJA LA USART2 */
    HAL_GPIO_Init(GPIOA, &gpio);                             /* LA HAL ESCRIBE MODER, OTYPER, OSPEEDR, PUPDR Y AFRL */

    /* 3. DMA DE RECEPCION: USART2_RX = DMA1, STREAM 5, CANAL 4 */
    hdma_usart2_rx.Instance                 = DMA1_Stream5;  /* TABLA DE DMA DEL MANUAL: USART2_RX ESTA EN EL DMA1, STREAM 5 */
    hdma_usart2_rx.Init.Channel             = DMA_CHANNEL_4;  /* DMA1_S5CR, BITS CHSEL = 100: CANAL 4 (USART2_RX) */
    hdma_usart2_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;  /* DMA1_S5CR, BITS DIR = 00: DEL PERIFERICO (USART2_DR) A LA MEMORIA */
    hdma_usart2_rx.Init.PeriphInc           = DMA_PINC_DISABLE;  /* DMA1_S5CR, BIT PINC = 0: SIEMPRE LEE DE LA MISMA DIRECCION (USART2_DR) */
    hdma_usart2_rx.Init.MemInc              = DMA_MINC_ENABLE;  /* DMA1_S5CR, BIT MINC = 1: EN MEMORIA AVANZA UNA POSICION POR BYTE */
    hdma_usart2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;  /* DMA1_S5CR, BITS PSIZE = 00: CADA DATO DEL PERIFERICO ES DE 8 BITS */
    hdma_usart2_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;  /* DMA1_S5CR, BITS MSIZE = 00: SE GUARDA COMO 8 BITS */
    hdma_usart2_rx.Init.Mode                = DMA_NORMAL;    /* DMA1_S5CR, BIT CIRC = 0: MODO NORMAL, LO REARRANCO YO DESPUES DE CADA BLOQUE */
    hdma_usart2_rx.Init.Priority            = DMA_PRIORITY_HIGH;  /* DMA1_S5CR, BITS PL = 10: PRIORIDAD ALTA PARA NO PERDER BYTES */
    hdma_usart2_rx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;  /* DMA1_S5FCR, BIT DMDIS = 0: MODO DIRECTO, SIN FIFO */
    if (HAL_DMA_Init(&hdma_usart2_rx) != HAL_OK) {           /* LA HAL ESCRIBE DMA1_S5CR Y DMA1_S5FCR */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    __HAL_LINKDMA(huart, hdmarx, hdma_usart2_rx);            /* UNO LA UART CON SU DMA (huart2.hdmarx APUNTA A hdma_usart2_rx) */

    /* 4. NVIC */
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 2, 0);           /* NVIC: PRIORIDAD 2 PARA EL DMA DE RECEPCION */
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);                   /* NVIC_ISER: HABILITO LA LINEA DMA1_Stream5 */
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);                 /* NVIC: PRIORIDAD 2 PARA LA USART2 (AVISO DE IDLE) */
    HAL_NVIC_EnableIRQ(USART2_IRQn);                         /* NVIC_ISER: HABILITO LA LINEA USART2 */
}

/* LLEGO UN BLOQUE DE LETRAS: LAS AGREGO A LA LINEA Y REARRANCO EL DMA */
/* ---------------------------------------------------------------------------
 * HAL_UARTEx_RxEventCallback()
 * QUE HACE : Recibe el bloque de bytes que llego por la UART y lo pega a la linea.
 * COMO     : Recorre los Size bytes de rx_dma_buf, los pasa a serial_add_byte() y
 *            vuelve a armar el DMA.
 * LA LLAMA : La HAL, desde USART2_IRQHandler (IDLE) o DMA1_Stream5_IRQHandler
 *            (buffer lleno).
 * --------------------------------------------------------------------------- */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)  /* LA LLAMA LA HAL CON IDLE (LINEA QUIETA) O CON EL BUFFER LLENO; Size = BYTES QUE LLEGARON */
{
    if (huart->Instance == USART2) {                         /* ME ASEGURO DE QUE SEA LA USART2 */
        if (Size > RX_DMA_SIZE) {                            /* SI LA HAL REPORTA MAS DE LO QUE CABE... */
            Size = RX_DMA_SIZE;                              /* ...NUNCA LEO MAS ALLA DEL BUFFER */
        }
        for (uint16_t i = 0U; i < Size; i++) {               /* RECORRO LOS BYTES QUE LLEGARON */
            serial_add_byte(rx_dma_buf[i]);                  /* Y LOS VOY PEGANDO A LA LINEA */
        }
        serial_start_rx();                                   /* VUELVO A ARMAR EL DMA PARA EL SIGUIENTE BLOQUE (MODO NORMAL) */
    }
}

/* SI HAY UN ERROR (POR EJEMPLO OVERRUN) LA RECEPCION SE DETIENE: LA REARRANCO */
/* ---------------------------------------------------------------------------
 * HAL_UART_ErrorCallback()
 * QUE HACE : Recupera la recepcion si hubo un error (overrun, ruido, trama).
 * COMO     : Vuelve a arrancar la recepcion por DMA; sin esto la UART dejaria de
 *            recibir.
 * LA LLAMA : La HAL, desde USART2_IRQHandler.
 * --------------------------------------------------------------------------- */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)       /* LA LLAMA LA HAL SI HAY UN ERROR: ORE (OVERRUN), FE (TRAMA) O NE (RUIDO) EN USART2_SR */
{
    if (huart->Instance == USART2) {                         /* ME ASEGURO DE QUE SEA LA USART2 */
        serial_start_rx();                                   /* EL ERROR DETIENE LA RECEPCION: LA VUELVO A ARRANCAR */
    }
}

/* ================= FUNCIONES PRIVADAS ================= */

/* EL DMA LLENA rx_dma_buf HASTA UNA PAUSA. APAGO EL AVISO DE MEDIO BUFFER (HT) */
/* ---------------------------------------------------------------------------
 * serial_start_rx()
 * QUE HACE : Arma el DMA para recibir hasta que la linea quede quieta.
 * COMO     : HAL_UARTEx_ReceiveToIdle_DMA (NDTR = 32, DMAR e IDLEIE) y apaga el
 *            aviso de media transferencia (HTIE).
 * LA LLAMA : serial_init() y los dos callbacks de la UART.
 * --------------------------------------------------------------------------- */
static void serial_start_rx(void)                           /* ARMA EL DMA PARA RECIBIR */
{
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart2, rx_dma_buf, RX_DMA_SIZE) == HAL_OK) {  /* DMA1_S5NDTR = 32, M0AR = rx_dma_buf, USART2_CR3 DMAR = 1, CR1 IDLEIE = 1 Y EN = 1 DEL STREAM */
        __HAL_DMA_DISABLE_IT(&hdma_usart2_rx, DMA_IT_HT);    /* DMA1_S5CR, BIT HTIE = 0: NO NECESITO EL AVISO DE LA MITAD DEL BUFFER */
    }
}

/* AGREGA UNA LETRA A LA LINEA. CON ENTER LA LINEA QUEDA LISTA PARA EL LAZO */
/* ---------------------------------------------------------------------------
 * serial_add_byte()
 * QUE HACE : Agrega un byte a la linea que se esta armando.
 * COMO     : Si es Enter (\r o \n) y la linea tiene algo, la cierra con \0, la
 *            copia a line_ready y levanta la bandera; si no, guarda la letra si
 *            cabe.
 * LA LLAMA : HAL_UARTEx_RxEventCallback, por cada byte recibido.
 * --------------------------------------------------------------------------- */
static void serial_add_byte(uint8_t byte_aux)               /* AGREGA UNA LETRA A LA LINEA */
{
    if ((byte_aux == '\r') || (byte_aux == '\n')) {          /* LLEGO UN ENTER: \r (13) O \n (10) */
        if (line_build_len > 0U) {                           /* SOLO SI LA LINEA TIENE ALGO (ASI CR+LF NO DA DOS LINEAS) */
            line_build[line_build_len] = '\0';               /* CIERRO EL TEXTO CON '\0' */
            (void)memcpy(line_ready, line_build, line_build_len + 1U);  /* COPIO LA LINEA A line_ready */
            line_build_len = 0U;                             /* EMPIEZO UNA LINEA NUEVA */
            line_ready_flag = true;                          /* LEVANTO LA BANDERA PARA LA FSM */
        }
    }
    else if (line_build_len < (SERIAL_LINE_SIZE - 1U)) {     /* SI TODAVIA CABE (DEJO ESPACIO PARA EL '\0') */
        line_build[line_build_len] = (char)byte_aux;         /* GUARDO LA LETRA */
        line_build_len++;                                    /* Y AVANZO */
    }
}

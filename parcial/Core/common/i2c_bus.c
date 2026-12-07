/*
 ==============================================================================
 i2c_bus.c - BUS I2C1 EN PB8 (SCL) Y PB9 (SDA) A 100 kHz
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Configura el I2C1 del micro como MAESTRO y da 4 funciones para hablar con
   los ESCLAVOS del bus: la LCD (PCF8574, direccion 0x24) y el reloj DS1307
   (direccion 0x68). Los dos comparten los mismos 2 cables, por eso el bus
   esta en su propio modulo y solo se configura la primera vez.

 COMO ES UNA TRANSFERENCIA I2C
   SCL = reloj (lo genera el maestro), SDA = datos (bidireccional).
   START (SDA baja mientras SCL esta en alto)
   -> 7 bits de direccion + 1 bit R/W (0 escribir, 1 leer)
   -> el esclavo contesta ACK (pone SDA en 0) si existe
   -> bytes de datos, cada uno con su ACK
   -> STOP (SDA sube mientras SCL esta en alto).
   Para LEER un registro (RTC): START, direccion+W, numero de registro,
   START repetido, direccion+R, bytes leidos, NACK al ultimo, STOP.
   La HAL pide la direccion corrida un bit a la izquierda (addr << 1) porque
   el bit 0 del primer byte es el bit R/W.

 DRENADOR ABIERTO
   Los pines solo pueden poner la linea en 0; el 1 lo dan las resistencias
   pull-up de los modulos (a 5 V). PB8 y PB9 son tolerantes a 5 V (FT).

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR (GPIOBEN), RCC_APB1ENR (I2C1EN).
   GPIOB: MODER = 10 (alterna), OTYPER = 1 (drenador abierto),
          PUPDR = 00, AFRH = AF4 en PB8 y PB9.
   I2C1_CR2  : FREQ = 50 (MHz del bus APB1).
   I2C1_CCR  : F/S = 0 (modo estandar), CCR = 50 MHz / (2 x 100 kHz) = 250.
   I2C1_TRISE: 1000 ns / 20 ns + 1 = 51.
   I2C1_OAR1 : direccion propia (no se usa, el micro es maestro).
   I2C1_CR1  : PE (prende el periferico), START, STOP, ACK.
   I2C1_SR1  : SB (start enviado), ADDR (direccion con ACK), TXE, RXNE,
               BTF, AF (no hubo ACK).   I2C1_DR: byte que sale o entra.
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "i2c_bus.h"           /* MIS FUNCIONES PUBLICAS DEL BUS */
#include "system.h"            /* PARA USAR Error_Handler() */

#define I2C_TIMEOUT_MS      20U                              /* TIEMPO MAXIMO QUE ESPERO A QUE EL ESCLAVO CONTESTE */
#define I2C_READY_TRIALS    2U                               /* CUANTAS VECES PREGUNTO SI ALGUIEN CONTESTA EN UNA DIRECCION */

static I2C_HandleTypeDef hi2c1;                              /* HANDLE DE LA HAL DEL I2C1 */
static bool i2c_started = false;                             /* PARA NO CONFIGURARLO DOS VECES (LO LLAMAN LA LCD Y EL RTC) */

/* ================= CONFIGURACION ================= */
/* EL MISMO ORDEN DE SIEMPRE: RELOJES, PINES Y PERIFERICO */
/* ---------------------------------------------------------------------------
 * i2c_bus_init()
 * QUE HACE : Configura el I2C1 como maestro a 100 kHz en PB8 (SCL) y PB9 (SDA).
 * COMO     : Prende relojes de GPIOB e I2C1, pone los pines en AF4 drenador abierto
 *            sin pull, y HAL_I2C_Init escribe CR2 (FREQ = 50), CCR = 250, TRISE =
 *            51 y PE = 1. Solo se configura la primera vez.
 * LA LLAMA : lcd_init() y rtc_init() (el que llegue primero).
 * --------------------------------------------------------------------------- */
void i2c_bus_init(void)                                     /* CONFIGURA EL I2C1 */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA LOS PINES, TODO EN CERO */

    if (i2c_started) {                                       /* SI YA LO CONFIGURE ANTES... */
        return;                                              /* ...NO HAGO NADA */
    }

    /* 1. RELOJES: PUERTO B (PINES) E I2C1 */
    __HAL_RCC_GPIOB_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOBEN = 1: RELOJ DEL PUERTO B */
    __HAL_RCC_I2C1_CLK_ENABLE();                             /* RCC_APB1ENR, BIT I2C1EN = 1: RELOJ DEL I2C1 (BUS APB1, 50 MHz) */

    /* 2. PB8 Y PB9 PARA EL I2C1 (AF4). EL I2C ES DE DRENADOR ABIERTO (OD):
       LOS MODULOS YA TRAEN SUS RESISTENCIAS PULL-UP */
    gpio.Pin       = GPIO_PIN_8 | GPIO_PIN_9;                /* PB8 = SCL (RELOJ), PB9 = SDA (DATOS) */
    gpio.Mode      = GPIO_MODE_AF_OD;                        /* GPIOB_MODER = 10 (ALTERNA) Y OTYPER = 1 (DRENADOR ABIERTO): SOLO BAJO LA LINEA */
    gpio.Pull      = GPIO_NOPULL;                            /* GPIOB_PUPDR = 00: SIN PULL INTERNA, USO LAS PULL-UP DE LOS MODULOS */
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;                   /* GPIOB_OSPEEDR = 10 (ALTA): FLANCOS RAPIDOS */
    gpio.Alternate = GPIO_AF4_I2C1;                          /* GPIOB_AFRH = 0100 (AF4) EN PB8 Y PB9: LOS MANEJA EL I2C1 */
    HAL_GPIO_Init(GPIOB, &gpio);                             /* LA HAL ESCRIBE MODER, OTYPER, OSPEEDR, PUPDR Y AFRH DEL PUERTO B */

    /* 3. EL I2C1 COMO MAESTRO A 100 kHz */
    hi2c1.Instance             = I2C1;                       /* EL HANDLE APUNTA A LOS REGISTROS DEL I2C1 (BASE 0x40005400) */
    hi2c1.Init.ClockSpeed      = 100000U;                    /* MODO ESTANDAR 100 kHz: I2C1_CCR = 50 MHz / (2 x 100 kHz) = 250 Y TRISE = 51 */
    hi2c1.Init.DutyCycle       = I2C_DUTYCYCLE_2;            /* I2C1_CCR, BIT DUTY: SOLO IMPORTA EN MODO RAPIDO (400 kHz) */
    hi2c1.Init.OwnAddress1     = 0U;                         /* I2C1_OAR1 = 0: DIRECCION PROPIA COMO ESCLAVO, NO SE USA (SOY MAESTRO) */
    hi2c1.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;    /* I2C1_OAR1, BIT ADDMODE = 0: DIRECCIONES DE 7 BITS (0x24, 0x68) */
    hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;    /* I2C1_OAR2, BIT ENDUAL = 0: NO NECESITO UNA SEGUNDA DIRECCION PROPIA */
    hi2c1.Init.OwnAddress2     = 0U;                         /* I2C1_OAR2 = 0: NO SE USA */
    hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;    /* I2C1_CR1, BIT ENGC = 0: NO RESPONDO A LA LLAMADA GENERAL (DIRECCION 0x00) */
    hi2c1.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;      /* I2C1_CR1, BIT NOSTRETCH = 0: LOS ESCLAVOS PUEDEN SOSTENER SCL EN 0 SI NECESITAN TIEMPO */
    if (HAL_I2C_Init(&hi2c1) != HAL_OK) {                    /* LA HAL ESCRIBE CR2 (FREQ = 50), CCR, TRISE, OAR1 Y PONE PE = 1 EN CR1 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    i2c_started = true;                                      /* YA QUEDO LISTO: LA PROXIMA VEZ NO LO VUELVO A CONFIGURAR */
}

/* ================= HAY ALGUIEN EN ESA DIRECCION ================= */
/* LA HAL PIDE LA DIRECCION CORRIDA UN BIT A LA IZQUIERDA (EL BIT 0 ES LECTURA/ESCRITURA) */
/* ---------------------------------------------------------------------------
 * i2c_bus_is_ready()
 * QUE HACE : Pregunta si hay un esclavo en una direccion.
 * COMO     : Manda START + direccion; si alguien responde ACK devuelve true (lo
 *            intenta 2 veces).
 * LA LLAMA : lcd_init() (0x24) y rtc_init() (0x68).
 * --------------------------------------------------------------------------- */
bool i2c_bus_is_ready(uint8_t addr)                         /* PREGUNTA SI UN ESCLAVO CONTESTA */
{
    return (HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(addr << 1), I2C_READY_TRIALS,  /* START + DIRECCION + W; SI EL ESCLAVO PONE SDA EN 0 (ACK) EXISTE. SE INTENTA 2 VECES */
                                  I2C_TIMEOUT_MS) == HAL_OK);  /* true SI ALGUIEN CONTESTO CON ACK */
}

/* ================= ENVIAR BYTES ================= */
/* LA USA LA LCD: MANDA UNO O VARIOS BYTES SEGUIDOS AL PCF8574 */
/* ---------------------------------------------------------------------------
 * i2c_bus_write()
 * QUE HACE : Envia varios bytes seguidos a un esclavo.
 * COMO     : START + direccion de escritura + los bytes (cada uno con ACK) + STOP.
 * LA LLAMA : La LCD (lcd_send y lcd_send_nibble).
 * --------------------------------------------------------------------------- */
bool i2c_bus_write(uint8_t addr, const uint8_t *data, uint16_t len) /* ENVIA BYTES A UN ESCLAVO */
{
    return (HAL_I2C_Master_Transmit(&hi2c1, (uint16_t)(addr << 1), (uint8_t *)data,  /* START + (DIRECCION << 1 | 0) + LOS BYTES DE data (CADA UNO CON SU ACK) + STOP */
                                    len, I2C_TIMEOUT_MS) == HAL_OK);  /* true SI TODOS LOS BYTES RECIBIERON ACK */
}

/* ================= LEER REGISTROS ================= */
/* LA USA EL RTC: PRIMERO DIGO QUE REGISTRO QUIERO Y LUEGO LEO len BYTES DESDE AHI */
/* ---------------------------------------------------------------------------
 * i2c_bus_read_reg()
 * QUE HACE : Lee len registros de un esclavo empezando en reg.
 * COMO     : START + direccion W + reg, START repetido + direccion R, lee los bytes
 *            (NACK al ultimo) + STOP.
 * LA LLAMA : El RTC (rtc_read, rtc_is_running, rtc_init).
 * --------------------------------------------------------------------------- */
bool i2c_bus_read_reg(uint8_t addr, uint8_t reg, uint8_t *data, uint16_t len) /* LEE REGISTROS DE UN ESCLAVO */
{
    return (HAL_I2C_Mem_Read(&hi2c1, (uint16_t)(addr << 1), reg, I2C_MEMADD_SIZE_8BIT,  /* START + DIR+W + reg, START REPETIDO + DIR+R, LEE len BYTES (NACK AL ULTIMO) + STOP */
                             data, len, I2C_TIMEOUT_MS) == HAL_OK);  /* LOS BYTES LEIDOS QUEDAN EN data; true SI TODO SALIO BIEN */
}

/* ================= ESCRIBIR REGISTROS ================= */
/* LA USA EL RTC: ESCRIBE len BYTES EMPEZANDO EN EL REGISTRO reg */
/* ---------------------------------------------------------------------------
 * i2c_bus_write_reg()
 * QUE HACE : Escribe len registros de un esclavo empezando en reg.
 * COMO     : START + direccion W + reg + los datos + STOP; el esclavo avanza solo
 *            de registro.
 * LA LLAMA : El RTC (rtc_write).
 * --------------------------------------------------------------------------- */
bool i2c_bus_write_reg(uint8_t addr, uint8_t reg, const uint8_t *data, uint16_t len) /* ESCRIBE REGISTROS DE UN ESCLAVO */
{
    return (HAL_I2C_Mem_Write(&hi2c1, (uint16_t)(addr << 1), reg, I2C_MEMADD_SIZE_8BIT,  /* START + DIR+W + reg + LOS DATOS (EL ESCLAVO AVANZA SOLO DE REGISTRO) + STOP */
                              (uint8_t *)data, len, I2C_TIMEOUT_MS) == HAL_OK);  /* true SI EL ESCLAVO RECIBIO TODO CON ACK */
}

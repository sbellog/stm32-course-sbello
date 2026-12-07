/*
 ==============================================================================
 mco.c - SALIDA DE RELOJ MCO1 POR EL PIN PA8
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   El MCO1 (Microcontroller Clock Output 1) saca por un pin una copia de uno
   de los relojes internos, para poder medirlo con el osciloscopio.
   En el F411 el MCO1 solo sale por PA8, con la funcion alterna AF0.
   Antes del pin hay un multiplexor que escoge la fuente (HSI, LSE, HSE o PLL;
   el examen pide HSI, LSE y PLL) y despues un prescaler que divide de 1 a 5.

 QUE SE DEBE VER EN PA8
   HSI / 1 = 16 MHz      PLL / 5 = 20 MHz (arranque)      LSE / 1 = 32.768 kHz
   El pin no saca bien senales de mas de ~50 MHz (se deforman), por eso se
   arranca con el PLL dividido en 5.

 EL LSE (CRISTAL DE 32.768 kHz DE LA NUCLEO)
   Esta en el "dominio de backup" (registro RCC_BDCR), que despues del reset
   queda protegido contra escritura. Para prenderlo primero hay que poner el
   bit DBP en PWR_CR (HAL_PWR_EnableBkUpAccess). Puede tardar hasta 2 s en
   arrancar; si no arranca, el programa sigue sin LSE.

 PERIFERICOS Y REGISTROS
   RCC_APB1ENR : PWREN.          PWR_CR   : DBP (permiso de escritura en backup).
   RCC_BDCR    : LSEON, LSERDY.
   RCC_CFGR    : MCO1 (bits 22:21, fuente: 00 HSI, 01 LSE, 10 HSE, 11 PLL)
                 MCO1PRE (bits 26:24, divisor: 0xx = /1, 100 = /2 ... 111 = /5).
   GPIOA       : PA8 en MODER = 10 (alterna), AFRH = AF0, OSPEEDR = muy alta.
   Comandos de la terminal: mco    mco src hsi|lse|pll    mco div 1..5
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "mco.h"               /* MIS FUNCIONES PUBLICAS DEL MCO */

static mco_src_t mco_src = MCO_SRC_PLL;                      /* FUENTE QUE ESTA SALIENDO AHORA POR PA8 */
static uint32_t mco_div = 5U;                                /* DIVISOR ACTUAL (CAMPO MCO1PRE) */
static bool lse_ok = false;                                  /* true SI EL LSE ARRANCO (LSERDY = 1) */

static void mco_apply(void);                                 /* FUNCION PRIVADA QUE ESCRIBE RCC_CFGR Y CONFIGURA PA8 */

/* ================= ARRANQUE ================= */
/* ---------------------------------------------------------------------------
 * mco_init()
 * QUE HACE : Prende el cristal LSE y saca el reloj PLL / 5 = 20 MHz por PA8.
 * COMO     : Da permiso de escritura en el dominio de backup (PWR_CR DBP), prende
 *            el LSE (RCC_BDCR LSEON), guarda si arranco y aplica PLL / 5 con
 *            mco_apply().
 * LA LLAMA : main(), una sola vez.
 * --------------------------------------------------------------------------- */
void mco_init(void)                                         /* PRENDE EL LSE Y ACTIVA EL MCO1 */
{
    RCC_OscInitTypeDef osc = {0};                            /* ESTRUCTURA DE LA HAL PARA OSCILADORES, TODO EN CERO */

    /* 1. PERMISO PARA ESCRIBIR EN EL DOMINIO DE BACKUP (DONDE ESTA EL LSE) */
    __HAL_RCC_PWR_CLK_ENABLE();                              /* RCC_APB1ENR, BIT PWREN = 1: RELOJ DEL BLOQUE PWR */
    HAL_PWR_EnableBkUpAccess();                              /* PWR_CR, BIT DBP = 1: QUITO LA PROTECCION DEL DOMINIO DE BACKUP (RCC_BDCR) */

    /* 2. PRENDO EL LSE. SI LA PLACA NO TUVIERA EL CRISTAL, LA HAL ESPERA Y DEVUELVE ERROR:
       EN ESE CASO SIGO SIN LSE (NO DETENGO EL PROGRAMA) */
    osc.OscillatorType = RCC_OSCILLATORTYPE_LSE;             /* SOLO VOY A CONFIGURAR EL LSE */
    osc.LSEState       = RCC_LSE_ON;                         /* RCC_BDCR, BIT LSEON = 1: PRENDO EL OSCILADOR DEL CRISTAL DE 32.768 kHz */
    osc.PLL.PLLState   = RCC_PLL_NONE;                       /* NO TOCO EL PLL: YA ESTA CORRIENDO EL SISTEMA A 100 MHz */
    lse_ok = (HAL_RCC_OscConfig(&osc) == HAL_OK);            /* LA HAL ESPERA LSERDY = 1 EN RCC_BDCR (CON TIEMPO LIMITE); GUARDO SI ARRANCO */

    /* 3. MCO1 ACTIVO CON EL PLL / 5 */
    mco_src = MCO_SRC_PLL;                                   /* FUENTE INICIAL: PLL (100 MHz) */
    mco_div = 5U;                                            /* DIVIDIDO EN 5 -> 20 MHz EN PA8 */
    mco_apply();                                             /* ESCRIBO RCC_CFGR Y CONFIGURO PA8 */
}

/* ================= CAMBIAR LA SENAL ================= */
/* LA USA EL COMANDO "mco src hsi|lse|pll" */
/* ---------------------------------------------------------------------------
 * mco_set_source()
 * QUE HACE : Cambia la senal que sale por PA8 (HSI, LSE o PLL).
 * COMO     : Revisa que la fuente exista (y que el LSE haya arrancado si la piden)
 *            y la aplica con mco_apply().
 * LA LLAMA : cmd_mco() con el comando mco src hsi|lse|pll.
 * --------------------------------------------------------------------------- */
bool mco_set_source(mco_src_t src)                          /* CAMBIA LA FUENTE DEL MCO1 */
{
    if ((src > MCO_SRC_PLL) || ((src == MCO_SRC_LSE) && !lse_ok)) {  /* FUENTE INVALIDA, O PIDEN LSE Y EL CRISTAL NO ARRANCO */
        return false;                                        /* NO CAMBIO NADA */
    }
    mco_src = src;                                           /* GUARDO LA NUEVA FUENTE */
    mco_apply();                                             /* ESCRIBO LOS BITS MCO1 DE RCC_CFGR */
    return true;                                             /* CAMBIO HECHO */
}

/* ================= CAMBIAR EL PRESCALER ================= */
/* LA USA EL COMANDO "mco div 1..5" */
/* ---------------------------------------------------------------------------
 * mco_set_prescaler()
 * QUE HACE : Cambia el divisor del MCO1 (1 a 5).
 * COMO     : Revisa el rango, guarda el divisor y lo aplica con mco_apply().
 * LA LLAMA : cmd_mco() con el comando mco div N.
 * --------------------------------------------------------------------------- */
bool mco_set_prescaler(uint32_t div)                        /* CAMBIA EL DIVISOR DEL MCO1 */
{
    if ((div < 1U) || (div > 5U)) {                          /* EL CAMPO MCO1PRE SOLO DIVIDE ENTRE 1 Y 5 */
        return false;                                        /* FUERA DE RANGO: NO CAMBIO NADA */
    }
    mco_div = div;                                           /* GUARDO EL NUEVO DIVISOR */
    mco_apply();                                             /* ESCRIBO LOS BITS MCO1PRE DE RCC_CFGR */
    return true;                                             /* CAMBIO HECHO */
}

/* ---------------------------------------------------------------------------
 * mco_get_source()
 * QUE HACE : Devuelve la fuente que esta saliendo por PA8.
 * COMO     : Devuelve la variable mco_src.
 * LA LLAMA : cmd_mco() para mostrar el estado.
 * --------------------------------------------------------------------------- */
mco_src_t mco_get_source(void)
{
    return mco_src;                                          /* FUENTE ACTUAL (LA USA EL COMANDO mco) */
}

/* ---------------------------------------------------------------------------
 * mco_get_prescaler()
 * QUE HACE : Devuelve el divisor actual.
 * COMO     : Devuelve la variable mco_div.
 * LA LLAMA : cmd_mco() para mostrar el estado.
 * --------------------------------------------------------------------------- */
uint32_t mco_get_prescaler(void)                            /* DEVUELVE EL DIVISOR ACTUAL */
{
    return mco_div;                                          /* DIVISOR ACTUAL */
}

/* NOMBRE DE LA FUENTE PARA IMPRIMIRLO POR LA UART */
/* ---------------------------------------------------------------------------
 * mco_source_name()
 * QUE HACE : Convierte la fuente en texto ("HSI", "LSE" o "PLL").
 * COMO     : Busca el nombre en un arreglo; si el valor no existe devuelve "?".
 * LA LLAMA : cmd_mco() para imprimir la respuesta.
 * --------------------------------------------------------------------------- */
const char *mco_source_name(mco_src_t src)                  /* DEVUELVE EL NOMBRE DE LA FUENTE */
{
    static const char *names[3] = {"HSI", "LSE", "PLL"};     /* NOMBRES EN EL MISMO ORDEN DEL enum mco_src_t */

    return (src <= MCO_SRC_PLL) ? names[src] : "?";          /* SI EL VALOR NO EXISTE DEVUELVO ? */
}

/* FRECUENCIA ESPERADA EN EL PIN: LA DE LA FUENTE DIVIDIDA EN EL PRESCALER */
/* ---------------------------------------------------------------------------
 * mco_get_output_hz()
 * QUE HACE : Calcula la frecuencia que se debe medir en PA8.
 * COMO     : Toma la frecuencia de la fuente (16 MHz, 32768 Hz o 100 MHz) y la
 *            divide por el prescaler.
 * LA LLAMA : cmd_mco() para imprimir la respuesta.
 * --------------------------------------------------------------------------- */
uint32_t mco_get_output_hz(void)                            /* CALCULA LA FRECUENCIA QUE DEBE SALIR POR PA8 */
{
    uint32_t src_hz;                                         /* FRECUENCIA DE LA FUENTE ANTES DEL PRESCALER */

    switch (mco_src) {                                       /* SEGUN LA FUENTE ACTUAL... */
    case MCO_SRC_HSI:                                       /* HSI */
        src_hz = HSI_VALUE;                                  /* HSI = 16 000 000 Hz */
        break;
    case MCO_SRC_LSE:                                       /* LSE */
        src_hz = LSE_VALUE;                                  /* LSE = 32 768 Hz */
        break;
    default:
        src_hz = HAL_RCC_GetSysClockFreq();                  /* EL PLL ES EL RELOJ DEL SISTEMA: 100 MHz */
        break;
    }
    return src_hz / mco_div;                                 /* FRECUENCIA QUE SE DEBE MEDIR EN PA8 */
}

/* ---------------------------------------------------------------------------
 * mco_lse_ready()
 * QUE HACE : Dice si el cristal LSE arranco.
 * COMO     : Devuelve lse_ok, que guardo mco_init().
 * LA LLAMA : cmd_mco() (muestra LSE OK o NO ARRANCO).
 * --------------------------------------------------------------------------- */
bool mco_lse_ready(void)                                    /* true SI EL LSE ARRANCO */
{
    return lse_ok;                                           /* true SI EL CRISTAL DE 32.768 kHz ARRANCO */
}

/* ================= FUNCIONES PRIVADAS ================= */

/* LE PASA A LA HAL LA SENAL Y EL PRESCALER. HAL_RCC_MCOConfig() TAMBIEN
   CONFIGURA PA8 COMO FUNCION ALTERNA AF0 (MCO1) A VELOCIDAD MUY ALTA */
/* ---------------------------------------------------------------------------
 * mco_apply()
 * QUE HACE : Escribe en el hardware la fuente y el divisor guardados.
 * COMO     : Con HAL_RCC_MCOConfig pone PA8 en AF0 y escribe los bits MCO1 y
 *            MCO1PRE de RCC_CFGR.
 * LA LLAMA : mco_init(), mco_set_source() y mco_set_prescaler().
 * --------------------------------------------------------------------------- */
static void mco_apply(void)                                 /* LE PASA FUENTE Y DIVISOR A LA HAL */
{
    static const uint32_t src_table[3] = {RCC_MCO1SOURCE_HSI, RCC_MCO1SOURCE_LSE, RCC_MCO1SOURCE_PLLCLK};  /* VALORES DE LOS BITS MCO1 (22:21) DE RCC_CFGR: HSI, LSE, PLL */
    static const uint32_t div_table[5] = {RCC_MCODIV_1, RCC_MCODIV_2, RCC_MCODIV_3, RCC_MCODIV_4, RCC_MCODIV_5};  /* VALORES DE LOS BITS MCO1PRE (26:24) DE RCC_CFGR: /1 A /5 */

    HAL_RCC_MCOConfig(RCC_MCO1, src_table[mco_src], div_table[mco_div - 1U]);  /* LA HAL PONE PA8 EN AF0 A VELOCIDAD MUY ALTA Y ESCRIBE MCO1 Y MCO1PRE EN RCC_CFGR */
}

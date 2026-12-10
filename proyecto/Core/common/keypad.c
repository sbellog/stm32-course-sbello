/*
 ==============================================================================
 keypad.c - TECLADO MATRICIAL 4x4 DE MEMBRANA CON BARRIDO POR TIMER
 ==============================================================================
 COMO ESTA HECHO EL TECLADO
   Las 16 teclas forman una matriz de 4 filas x 4 columnas. Cada tecla es un
   interruptor que, al oprimirla, une SU fila con SU columna. No hay nada mas
   adentro: ni resistencias ni diodos. Por eso con 8 cables se leen 16 teclas.

                  COL0(PB13) COL1(PB15) COL2(PB14) COL3(PB1)
     FILA0 (PC0) ----[1]--------[2]--------[3]--------[A]
     FILA1 (PC1) ----[4]--------[5]--------[6]--------[B]
     FILA2 (PC2) ----[7]--------[8]--------[9]--------[C]
     FILA3 (PC3) ----[*]--------[0]--------[#]--------[D]

 COMO SE LEE (BARRIDO)
   - Las 4 columnas son ENTRADAS con pull-up interno: si nadie las toca leen 1.
   - Las 4 filas son SALIDAS. En cada momento solo UNA fila esta en 0; las
     otras tres estan sueltas (drenador abierto en 1 = el pin no hace nada).
   - Si con la FILA1 en 0 la COL2 lee 0, es porque alguien oprimio la tecla
     que une FILA1 con COL2, o sea el "6".
   - Se pasa por las 4 filas, una por una, y se vuelve a empezar.

   Uso drenador abierto (open drain) en las filas y no push-pull porque si
   alguien oprime dos teclas de la misma columna al tiempo, una fila en 1
   quedaria pegada directo a una fila en 0 (corto). Con drenador abierto la
   fila "en 1" esta suelta y no pasa nada.

 QUIEN MARCA EL RITMO: EL TIM9
   El TIM9 (16 bits, bus APB2 a 100 MHz) desborda cada 2 ms. Su interrupcion
   solo levanta keypad_tick_flag. La FSM ve la bandera (evento
   EV_KEYPAD_TICK) y llama keypad_scan_step(), que hace un paso del barrido:
     1. Lee las 4 columnas de la fila que esta en 0 desde el paso anterior.
     2. Suelta esa fila y pone en 0 la siguiente.
   Asi, entre poner la fila en 0 y leerla pasan 2 ms: los pines tienen tiempo
   de sobra para estabilizarse. Cada 4 pasos (8 ms) se termina un barrido.

 ANTIRREBOTE
   Al oprimir una tecla de membrana el contacto "rebota" unos milisegundos.
   Una tecla solo se acepta si sale igual en 3 barridos seguidos (24 ms).
   Ademas se entrega UNA sola vez por pulsacion: para que vuelva a salir hay
   que soltarla (que se lean 3 barridos sin tecla) y oprimirla otra vez.

 PERIFERICOS Y REGISTROS
   RCC_AHB1ENR : GPIOBEN, GPIOCEN.   RCC_APB2ENR : TIM9EN.
   GPIOC_MODER (PC0..PC3 = 01 salida), GPIOC_OTYPER (1 = drenador abierto),
   GPIOC_BSRR (poner en 0 o soltar una fila).
   GPIOB_MODER (PB13, PB14, PB15 Y PB1 = 00 entrada), GPIOB_PUPDR (01 = pull-up),
   GPIOB_IDR (leer las columnas).
   TIM9_PSC = 9999 (cuenta a 10 kHz), TIM9_ARR = 19 (desborda cada 2 ms),
   TIM9_DIER (UIE), TIM9_SR (UIF). NVIC: linea TIM1_BRK_TIM9_IRQn.
 ==============================================================================
*/
#include "stm32f4xx_hal.h"     /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "keypad.h"            /* MIS FUNCIONES PUBLICAS DEL TECLADO */
#include "system.h"            /* PARA USAR Error_Handler() */

#define KP_ROWS             4U                               /* CANTIDAD DE FILAS */
#define KP_COLS             4U                               /* CANTIDAD DE COLUMNAS */
#define KP_ROW_PORT         GPIOC                            /* LAS FILAS ESTAN EN EL PUERTO C */
#define KP_COL_PORT         GPIOB                            /* LAS COLUMNAS ESTAN EN EL PUERTO B */
#define KP_TIM              TIM9                             /* EL TIM9: TIMER SENCILLO DE 16 BITS EN EL BUS APB2 */
#define KP_TICK_HZ          10000U                           /* EL CONTADOR DEL TIM9 AVANZA A 10 kHz (0.1 ms POR CUENTA) */
#define KP_STEP_MS          2U                               /* CADA CUANTO SE LEE UNA FILA */
#define KP_STABLE_SCANS     3U                               /* BARRIDOS IGUALES SEGUIDOS PARA ACEPTAR UNA TECLA */

TIM_HandleTypeDef htim9;                                     /* HANDLE DE LA HAL DEL TIM9 (GLOBAL: LO USA EL VECTOR EN stm32f4xx_it.c) */

/* PINES DE CADA FILA Y DE CADA COLUMNA, EN ORDEN */
static const uint16_t row_pin[KP_ROWS] = {GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2, GPIO_PIN_3};      /* PC0, PC1, PC2, PC3 */
/* OJO: EN MI CABLEADO LA COLUMNA 2 QUEDO EN PB15 Y LA 3 EN PB14 (AL PROBAR SALIAN TROCADOS EL 2 Y EL 3),
   ASI QUE LAS PONGO EN ESTE ORDEN. LA TABLA DICE: COLUMNA 1, 2, 3, 4 -> QUE PIN LA LEE */
static const uint16_t col_pin[KP_COLS] = {GPIO_PIN_13, GPIO_PIN_15, GPIO_PIN_14, GPIO_PIN_1};   /* COL 1 = PB13, COL 2 = PB15, COL 3 = PB14, COL 4 = PB1 */

/* QUE LETRA HAY EN CADA CRUCE [FILA][COLUMNA]. SI AL PROBAR SALEN CAMBIADAS,
   SE ARREGLA AQUI SIN TOCAR LOS CABLES */
static const char key_map[KP_ROWS][KP_COLS] = {
    {'1', '2', '3', 'A'},                                    /* FILA 0 */
    {'4', '5', '6', 'B'},                                    /* FILA 1 */
    {'7', '8', '9', 'C'},                                    /* FILA 2 */
    {'*', '0', '#', 'D'}                                     /* FILA 3 */
};

static volatile bool keypad_tick_flag = false;               /* LA LEVANTA LA INTERRUPCION DEL TIM9 (volatile PORQUE LA CAMBIA UNA INTERRUPCION) */
static uint8_t current_row = 0U;                             /* FILA QUE ESTA EN 0 EN ESTE MOMENTO */
static char scan_key = KEYPAD_NO_KEY;                        /* TECLA ENCONTRADA EN EL BARRIDO QUE VA EN CURSO */
static char last_scan_key = KEYPAD_NO_KEY;                   /* TECLA DEL BARRIDO ANTERIOR (PARA COMPARAR) */
static uint8_t stable_count = 0U;                            /* CUANTOS BARRIDOS SEGUIDOS HA SALIDO LA MISMA TECLA */
static char reported_key = KEYPAD_NO_KEY;                    /* ULTIMA TECLA QUE YA SE ENTREGO (PARA NO REPETIRLA) */

static uint32_t kp_timer_clock_hz(void);                     /* PRIVADA: RELOJ QUE LE LLEGA AL TIM9 */
static void     kp_select_row(uint8_t row);                  /* PRIVADA: PONE UNA FILA EN 0 Y SUELTA LAS DEMAS */
static char     kp_end_of_scan(void);                        /* PRIVADA: ANTIRREBOTE AL TERMINAR UN BARRIDO */

/* ================= CONFIGURACION ================= */
/* ---------------------------------------------------------------------------
 * keypad_init()
 * QUE HACE : Deja listo el teclado: filas, columnas y el TIM9 avisando cada 2 ms.
 * COMO     : Prende los relojes de GPIOB, GPIOC y TIM9; filas como salida de
 *            drenador abierto, columnas como entrada con pull-up; TIM9 con PSC =
 *            9999 y ARR = 19; interrupcion en el NVIC y arranca el timer.
 * LA LLAMA : app_init(), una sola vez.
 * --------------------------------------------------------------------------- */
void keypad_init(void)                                      /* CONFIGURA PINES Y TIM9 */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA CONFIGURAR PINES, TODO EN CERO */

    /* 1. PRENDO LOS RELOJES: PUERTO B (COLUMNAS), PUERTO C (FILAS) Y TIM9 */
    __HAL_RCC_GPIOB_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOBEN = 1 */
    __HAL_RCC_GPIOC_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOCEN = 1 */
    __HAL_RCC_TIM9_CLK_ENABLE();                             /* RCC_APB2ENR, BIT TIM9EN = 1 */

    /* 2. FILAS: SALIDAS DE DRENADOR ABIERTO, TODAS SUELTAS AL EMPEZAR */
    HAL_GPIO_WritePin(KP_ROW_PORT, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3, GPIO_PIN_SET);  /* GPIOC_BSRR: ODR EN 1 = FILAS SUELTAS ANTES DE VOLVERLAS SALIDAS */
    gpio.Pin   = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3;  /* PC0, PC1, PC2 Y PC3 */
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;                        /* GPIOC_MODER = 01 (SALIDA) Y GPIOC_OTYPER = 1 (DRENADOR ABIERTO) */
    gpio.Pull  = GPIO_NOPULL;                                /* GPIOC_PUPDR = 00: EL PULL-UP LO PONEN LAS COLUMNAS */
    gpio.Speed = GPIO_SPEED_FREQ_LOW;                        /* GPIOC_OSPEEDR = 00: VELOCIDAD BAJA, PARA UN TECLADO SOBRA */
    HAL_GPIO_Init(KP_ROW_PORT, &gpio);                       /* LA HAL ESCRIBE LOS REGISTROS DEL PUERTO C */

    /* 3. COLUMNAS: ENTRADAS CON PULL-UP (LEEN 1 SI NADIE OPRIME) */
    gpio.Pin   = GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15 | GPIO_PIN_1;   /* PB13, PB14, PB15 Y PB1 */
    gpio.Mode  = GPIO_MODE_INPUT;                            /* GPIOB_MODER = 00: ENTRADA */
    gpio.Pull  = GPIO_PULLUP;                                /* GPIOB_PUPDR = 01: PULL-UP INTERNO DE UNOS 40 kOHM A 3.3 V */
    HAL_GPIO_Init(KP_COL_PORT, &gpio);                       /* LA HAL ESCRIBE LOS REGISTROS DEL PUERTO B */

    /* 4. LA PRIMERA FILA QUEDA EN 0, LISTA PARA LEERLA EN EL PRIMER AVISO */
    current_row = 0U;                                        /* EMPIEZO EN LA FILA 0 */
    kp_select_row(current_row);                              /* PC0 EN 0, LAS DEMAS SUELTAS */

    /* 5. TIM9: DESBORDA CADA 2 ms */
    htim9.Instance               = KP_TIM;                   /* EL HANDLE APUNTA A LOS REGISTROS DEL TIM9 */
    htim9.Init.Prescaler         = (kp_timer_clock_hz() / KP_TICK_HZ) - 1U;  /* TIM9_PSC = 100 MHz / 10 kHz - 1 = 9999 */
    htim9.Init.CounterMode       = TIM_COUNTERMODE_UP;       /* CUENTA HACIA ARRIBA */
    htim9.Init.Period            = (KP_STEP_MS * (KP_TICK_HZ / 1000U)) - 1U;  /* TIM9_ARR = 2 x 10 - 1 = 19: DESBORDA CADA 2 ms */
    htim9.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;   /* SIN DIVISION EXTRA */
    htim9.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;  /* TIM9_CR1, BIT ARPE = 1 */
    if (HAL_TIM_Base_Init(&htim9) != HAL_OK) {               /* LA HAL ESCRIBE PSC, ARR Y CR1 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }

    /* 6. PRIMERO EL NVIC Y DESPUES ARRANCO EL TIMER */
    HAL_NVIC_SetPriority(TIM1_BRK_TIM9_IRQn, 2, 0);          /* NVIC: PRIORIDAD 2 (MAS IMPORTANTE QUE EL LED, QUE TIENE 3) */
    HAL_NVIC_EnableIRQ(TIM1_BRK_TIM9_IRQn);                  /* NVIC_ISER: HABILITO LA LINEA TIM1_BRK_TIM9 */
    if (HAL_TIM_Base_Start_IT(&htim9) != HAL_OK) {           /* TIM9_DIER, BIT UIE = 1 Y TIM9_CR1, BIT CEN = 1: ARRANCA */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
}

/* ================= LO QUE HACE LA INTERRUPCION ================= */
/* ---------------------------------------------------------------------------
 * keypad_tick_elapsed()
 * QUE HACE : Avisa que ya pasaron 2 ms y toca leer la siguiente fila.
 * COMO     : Solo levanta keypad_tick_flag. Nada de leer pines aqui: eso lo hace
 *            la FSM.
 * LA LLAMA : HAL_TIM_PeriodElapsedCallback (main.c) cuando desborda el TIM9.
 * --------------------------------------------------------------------------- */
void keypad_tick_elapsed(void)                              /* SE EJECUTA DENTRO DE LA INTERRUPCION */
{
    keypad_tick_flag = true;                                 /* LEVANTO LA BANDERA Y ME VOY */
}

/* ---------------------------------------------------------------------------
 * keypad_take_tick()
 * QUE HACE : Dice si el TIM9 aviso y baja la bandera.
 * COMO     : Lee keypad_tick_flag; si esta arriba la pone en false y devuelve true.
 * LA LLAMA : get_next_event() (app.c): si devuelve true es el evento
 *            EV_KEYPAD_TICK.
 * --------------------------------------------------------------------------- */
bool keypad_take_tick(void)                                 /* LEE Y BAJA LA BANDERA */
{
    if (!keypad_tick_flag) {                                 /* NO HA PASADO NADA? */
        return false;                                        /* NO HAY EVENTO */
    }
    keypad_tick_flag = false;                                /* BAJO LA BANDERA: ESTE AVISO YA SE ATENDIO */
    return true;                                             /* SI HAY EVENTO */
}

/* ================= UN PASO DEL BARRIDO ================= */
/* ---------------------------------------------------------------------------
 * keypad_scan_step()
 * QUE HACE : Lee la fila que esta en 0, pasa a la siguiente y, si se termino un
 *            barrido completo, aplica el antirrebote.
 * COMO     : Lee las 4 columnas con HAL_GPIO_ReadPin (GPIOB_IDR); la primera en 0
 *            da la tecla. Luego suelta la fila, prende la siguiente y, cuando
 *            vuelve a la fila 0, llama kp_end_of_scan().
 * LA LLAMA : STATE_KEYPAD_SCAN (app.c), cada 2 ms.
 * DEVUELVE : La tecla nueva ('0'..'9', 'A'..'D', '*', '#') o KEYPAD_NO_KEY.
 * --------------------------------------------------------------------------- */
char keypad_scan_step(void)                                 /* UN PASO DEL BARRIDO */
{
    uint8_t col = 0U;                                        /* COLUMNA QUE ESTOY REVISANDO */
    char new_key = KEYPAD_NO_KEY;                            /* LO QUE VOY A DEVOLVER */

    /* 1. LEO LAS 4 COLUMNAS DE LA FILA QUE ESTA EN 0 DESDE HACE 2 ms */
    for (col = 0U; col < KP_COLS; col++) {                   /* COLUMNA 0, 1, 2 Y 3 */
        if (HAL_GPIO_ReadPin(KP_COL_PORT, col_pin[col]) == GPIO_PIN_RESET) {  /* GPIOB_IDR: ESA COLUMNA ESTA EN 0? -> HAY UNA TECLA OPRIMIDA EN ESTE CRUCE */
            if (scan_key == KEYPAD_NO_KEY) {                 /* SOLO ME QUEDO CON LA PRIMERA QUE ENCUENTRE EN EL BARRIDO */
                scan_key = key_map[current_row][col];        /* BUSCO EN LA TABLA QUE LETRA ES */
            }
        }
    }

    /* 2. PASO A LA SIGUIENTE FILA (DESPUES DE LA 3 VUELVE A LA 0) */
    current_row++;                                           /* SIGUIENTE FILA */
    if (current_row >= KP_ROWS) {                            /* ME PASE DE LA ULTIMA? */
        current_row = 0U;                                    /* VUELVO A LA PRIMERA */
    }
    kp_select_row(current_row);                              /* ESA FILA EN 0, LAS OTRAS SUELTAS (SE LEE EN EL PROXIMO AVISO) */

    /* 3. SI VOLVI A LA FILA 0 ES PORQUE TERMINE UN BARRIDO COMPLETO */
    if (current_row == 0U) {                                 /* BARRIDO COMPLETO (CADA 8 ms) */
        new_key = kp_end_of_scan();                          /* ANTIRREBOTE: DICE SI HAY UNA TECLA NUEVA */
    }
    return new_key;                                          /* TECLA NUEVA O KEYPAD_NO_KEY */
}

/* ================= FUNCIONES PRIVADAS ================= */
/* ---------------------------------------------------------------------------
 * kp_end_of_scan()
 * QUE HACE : Antirrebote: decide si la tecla de este barrido ya es "de verdad".
 * COMO     : Compara con el barrido anterior. Si es igual cuenta un barrido mas;
 *            si cambia, vuelve a contar desde 1. Cuando llega a 3 barridos
 *            iguales y es distinta de la ultima entregada, la entrega.
 * LA LLAMA : keypad_scan_step(), cada vez que termina un barrido.
 * --------------------------------------------------------------------------- */
static char kp_end_of_scan(void)                            /* ANTIRREBOTE */
{
    char new_key = KEYPAD_NO_KEY;                            /* LO QUE VOY A DEVOLVER */

    if (scan_key == last_scan_key) {                         /* SALIO LO MISMO QUE EN EL BARRIDO ANTERIOR? */
        if (stable_count < KP_STABLE_SCANS) {                /* TODAVIA NO LLEGO A 3? */
            stable_count++;                                  /* UN BARRIDO IGUAL MAS */
        }
    }
    else {                                                   /* CAMBIO (SE OPRIMIO, SE SOLTO O ESTA REBOTANDO) */
        last_scan_key = scan_key;                            /* ME ACUERDO DE LA NUEVA LECTURA */
        stable_count = 1U;                                   /* EMPIEZO A CONTAR DE NUEVO */
    }

    if ((stable_count >= KP_STABLE_SCANS) && (last_scan_key != reported_key)) {  /* YA ESTA ESTABLE Y ES DISTINTA DE LO QUE YA AVISE? */
        reported_key = last_scan_key;                        /* LA MARCO COMO ENTREGADA (TAMBIEN CUANDO ES "SIN TECLA" = SE SOLTO) */
        new_key = reported_key;                              /* SI SE SOLTO, ESTO ES KEYPAD_NO_KEY Y NO SE AVISA NADA */
    }

    scan_key = KEYPAD_NO_KEY;                                /* EL PROXIMO BARRIDO EMPIEZA SIN TECLA */
    return new_key;                                          /* TECLA NUEVA O KEYPAD_NO_KEY */
}

/* ---------------------------------------------------------------------------
 * kp_select_row()
 * QUE HACE : Pone en 0 la fila pedida y deja sueltas las otras tres.
 * COMO     : Escribe 1 (suelta, por ser drenador abierto) en todas las filas y
 *            luego 0 en la pedida, con HAL_GPIO_WritePin (GPIOC_BSRR).
 * LA LLAMA : keypad_init() y keypad_scan_step().
 * --------------------------------------------------------------------------- */
static void kp_select_row(uint8_t row)                      /* ACTIVA UNA FILA */
{
    uint8_t i = 0U;                                          /* CONTADOR DE FILAS */

    for (i = 0U; i < KP_ROWS; i++) {                         /* RECORRO LAS 4 FILAS */
        HAL_GPIO_WritePin(KP_ROW_PORT, row_pin[i], GPIO_PIN_SET);  /* GPIOC_BSRR, BIT BSy: EN 1 = SUELTA (DRENADOR ABIERTO NO EMPUJA HACIA ARRIBA) */
    }
    HAL_GPIO_WritePin(KP_ROW_PORT, row_pin[row], GPIO_PIN_RESET);  /* GPIOC_BSRR, BIT BRy: ESTA FILA EN 0 */
}

/* ---------------------------------------------------------------------------
 * kp_timer_clock_hz()
 * QUE HACE : Calcula cuantos Hz le llegan al TIM9.
 * COMO     : Lee PCLK2; si APB2 no esta dividido el timer recibe lo mismo, si
 *            esta dividido recibe el doble.
 * LA LLAMA : keypad_init(), para calcular el prescaler.
 * --------------------------------------------------------------------------- */
static uint32_t kp_timer_clock_hz(void)                     /* RELOJ DEL TIM9 */
{
    uint32_t pclk2 = HAL_RCC_GetPCLK2Freq();                 /* FRECUENCIA DEL BUS APB2 (100 MHz) */

    if ((RCC->CFGR & RCC_CFGR_PPRE2) == RCC_CFGR_PPRE2_DIV1) {  /* BITS PPRE2 DE RCC_CFGR: APB2 SIN DIVIDIR? */
        return pclk2;                                        /* EL TIMER RECIBE LO MISMO: 100 MHz */
    }
    return 2U * pclk2;                                       /* SI ESTUVIERA DIVIDIDO, LOS TIMERS RECIBEN EL DOBLE */
}

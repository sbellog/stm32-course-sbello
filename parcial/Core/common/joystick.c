/*
 ==============================================================================
 joystick.c - JOYSTICK: ADC1 + DMA2 + TIM2 (MUESTREO) Y SW/B1 + EXTI + TIM9
 ==============================================================================
 QUE HACE ESTE ARCHIVO
   Lee las dos salidas analogicas del joystick (VRX en PA0, VRY en PA1) con el
   ADC1 de 12 bits a una frecuencia de muestreo fija que marca el TIM2, guarda
   las muestras en memoria con el DMA2 sin usar la CPU, convierte la posicion
   en una direccion (-1, 0, +1), hace la captura de 512 muestras por canal que
   pide el examen y atiende el boton SW del joystick (y el B1 de la NUCLEO)
   con antirrebote.

 ADC1 DISPARADO POR HARDWARE CON EL TIM2:
 *
 *   TIM2 (TRGO EN CADA UPDATE) --> ADC1 (EXTEN = FLANCO DE SUBIDA, EXTSEL = TIM2_TRGO)
 *   CADA PULSO DEL TIM2 CONVIERTE VRX Y LUEGO VRY. LA INTERRUPCION DEL TIM2 NO SE USA.
 *
 * EL DMA2 STREAM0 ESCRIBE LOS RESULTADOS EN adc_raw[], UNO TRAS OTRO:
 *   adc_raw = { X0, Y0, X1, Y1, X2, Y2, ... }   (1024 VALORES = 512 DE CADA CANAL)
 * EN MODO CIRCULAR: AL LLEGAR AL FINAL VUELVE A EMPEZAR SOLO.
 * EL DMA AVISA A LA MITAD (HT) Y AL FINAL (TC). EN ESOS AVISOS:
 *   - GUARDO LA ULTIMA LECTURA (LA USA EL JOYSTICK Y LA PANTALLA)
 *   - SI HAY UNA CAPTURA PEDIDA, AL FINAL DEL BUFFER SEPARO LOS 1024 VALORES
 *     EN DOS ARREGLOS DE 512: capture_x[] Y capture_y[]
 *
 * EL SW CIERRA A GND: PA4 (A2) CON EXTI EN FLANCO DE BAJADA.
 * EL ANTIRREBOTE ES POR HARDWARE, EN LA PROTOBOARD:
 *
 *   3V3 --[10 kOhm]--+-- SW DEL JOYSTICK (AL OPRIMIR UNE ESTE PUNTO CON GND)
 *                    |
 *                 [1 kOhm]
 *                    |
 *                    +-- PA4 (A2)
 *                    |
 *                 [100 nF]
 *                    |
 *   GND -------------+
 *
 *   AL SOLTAR, EL CAPACITOR SE CARGA POR 10k + 1k (TAU ~ 1.1 ms); AL OPRIMIR SE
 *   DESCARGA POR 1k (TAU ~ 0.1 ms). LOS REBOTES DEL BOTON DURAN MENOS QUE ESO Y
 *   NO ALCANZAN A LLEGAR AL PIN. EL SCHMITT TRIGGER DE LA ENTRADA DEL STM32
 *   CONVIERTE LA SUBIDA LENTA DEL CAPACITOR EN UN CAMBIO LIMPIO.
 * ADEMAS, CONFIRMO CADA PULSACION CON UN TIMER:
 *   EXTI (FLANCO DE BAJADA) -> ARRANCA EL TIM9 -> A LOS 30 ms, SI EL PIN SIGUE EN 0,
 *   ES UNA PULSACION DE VERDAD. SI FUE UN REBOTE, A LOS 30 ms EL PIN YA ESTA EN 1.
 *
 * EL JOYSTICK ESTA MONTADO GIRADO EN LA PROTOBOARD: EL EJE QUE LA PERSONA VE
 * COMO IZQUIERDA/DERECHA ES EL CANAL VRY, Y ARRIBA/ABAJO ES VRX. POR ESO
 * JOY_SWAP_XY INTERCAMBIA LOS EJES ANTES DE CALCULAR LA DIRECCION.
 * EL BOTON AZUL B1 (PC13) HACE LO MISMO, COMO RESPALDO (LA NUCLEO YA LE TRAE SU RC).
 
 COMO CONVIERTE EL ADC (APROXIMACIONES SUCESIVAS)
   1. Muestreo: un condensador interno se conecta al pin durante 56 ciclos
      del reloj del ADC y se carga al voltaje del joystick.
   2. Conversion: el condensador se desconecta y en 12 ciclos el ADC compara
      ese voltaje con 2048, 1024, 512... cuentas (un bit por ciclo).
   Resultado = Vin x 4095 / 3.3 V. Ej. 1.65 V -> ~2048 (palanca al centro).
   Tiempo por canal = (56 + 12) / 25 MHz = 2.72 us -> los dos: 5.44 us.

 REGISTROS DEL ADC1
   ADC_CCR   : ADCPRE = 01 -> reloj del ADC = PCLK2 / 4 = 25 MHz (max 36 MHz).
   ADC_CR1   : RES = 00 (12 bits), SCAN = 1 (varios canales), OVRIE = 1.
   ADC_CR2   : ADON (prende), CONT = 0, EXTEN = 01 (flanco de subida),
               EXTSEL = 0110 (TIM2_TRGO), ALIGN = 0 (derecha), DMA = 1, DDS = 1,
               EOCS = 0 (EOC al final de la secuencia).
   ADC_SQR1  : L = 0001 (2 conversiones).
   ADC_SQR3  : SQ1 = canal 0 (PA0), SQ2 = canal 1 (PA1).
   ADC_SMPR2 : SMP0 = SMP1 = 011 (56 ciclos).
   ADC_SR    : EOC, OVR (overrun).   ADC_DR: resultado (lo lee el DMA).

 REGISTROS DEL TIM2 (SOLO DISPARA EL ADC)
   TIM2_PSC = 0, TIM2_ARR = 100 MHz / frecuencia - 1 (20 kHz -> 4999),
   TIM2_CR2 : MMS = 010 (update -> TRGO).   TIM2_CR1: CEN, ARPE.

 REGISTROS DEL DMA2 STREAM 0
   DMA2_S0CR : CHSEL = 000 (canal 0 = ADC1), DIR = 00 (periferico a memoria),
               PINC = 0, MINC = 1, PSIZE = MSIZE = 01 (16 bits), CIRC = 1,
               PL = 10 (alta), HTIE y TCIE (avisos de mitad y final).
   DMA2_S0NDTR = 1024, DMA2_S0PAR = &ADC1_DR, DMA2_S0M0AR = adc_raw.
   DMA2_LISR : HTIF0, TCIF0 (banderas que revisa el vector).

 REGISTROS DE LOS BOTONES
   PA4 y PC13 en MODER = 00 (entrada).  SYSCFG_EXTICR2: EXTI4 = puerto A;
   SYSCFG_EXTICR4: EXTI13 = puerto C.  EXTI_IMR (bits 4 y 13 habilitados),
   EXTI_FTSR (flanco de bajada), EXTI_PR (bandera pendiente).
   TIM9_PSC = 9999 (10 kHz), TIM9_ARR = 299 (30 ms), TIM9_DIER: UIE.
 ==============================================================================
*/
#include "stm32f4xx_hal.h"                                  /* FUNCIONES Y ESTRUCTURAS DE LA HAL */
#include "joystick.h"                                       /* MIS FUNCIONES PUBLICAS DEL JOYSTICK */
#include "system.h"                                         /* PARA USAR Error_Handler() */

#define JOY_LOW_LIMIT       1000U                            /* UMBRAL BAJO: MENOR A 1000 CUENTAS (~0.8 V) = PALANCA A UN LADO (CENTRO ~2048) */
#define JOY_HIGH_LIMIT      3000U                            /* UMBRAL ALTO: MAYOR A 3000 CUENTAS (~2.4 V) = PALANCA AL OTRO LADO */
#define JOY_SWAP_XY         1U          /* 1U: IZQ/DER SE LEE DE VRY Y ARRIBA/ABAJO DE VRX (JOYSTICK GIRADO) */
#define JOY_INVERT_X        0U          /* PONER 1U SI IZQUIERDA/DERECHA QUEDAN AL REVES */
#define JOY_INVERT_Y        0U          /* PONER 1U SI ARRIBA/ABAJO QUEDAN AL REVES */
#define JOY_DEBOUNCE_MS     30U                              /* TIEMPO QUE CUENTA EL TIM9 PARA CONFIRMAR LA PULSACION */
#define JOY_TIM9_TICK_HZ    10000U                           /* EL TIM9 CUENTA A 10 kHz: CADA CUENTA ES 0.1 ms */
#define JOY_SW_PORT         GPIOA                            /* PUERTO DEL SW: GPIOA */
#define JOY_SW_PIN          GPIO_PIN_4                       /* PIN 4 (PA4 = A2 DE LA NUCLEO), LINEA EXTI4 */
#define JOY_B1_PORT         GPIOC                            /* PUERTO DEL BOTON AZUL: GPIOC */
#define JOY_B1_PIN          GPIO_PIN_13                      /* PIN 13 (PC13 = B1), LINEA EXTI13 */
#define JOY_RAW_SIZE        (2U * JOY_CAPTURE_SIZE)          /* 1024 POSICIONES: X E Y INTERCALADOS (VALOR DE DMA2_S0NDTR) */

ADC_HandleTypeDef hadc1;                                     /* HANDLE DEL ADC1 (GLOBAL: LO USA EL VECTOR ADC_IRQHandler) */
DMA_HandleTypeDef hdma_adc1;                                 /* HANDLE DEL DMA2 STREAM 0 (GLOBAL: LO USA EL VECTOR DMA2_Stream0_IRQHandler) */
TIM_HandleTypeDef htim2;                                     /* HANDLE DEL TIM2: EL QUE DISPARA EL ADC */
TIM_HandleTypeDef htim9;                                     /* HANDLE DEL TIM9: ANTIRREBOTE (GLOBAL: LO USA EL VECTOR) */
static volatile uint16_t pending_pin = 0U;                   /* PIN QUE SE ESTA CONFIRMANDO (GPIO_PIN_4 = SW O GPIO_PIN_13 = B1) */
static volatile uint16_t adc_raw[JOY_RAW_SIZE];              /* LO LLENA EL DMA DESDE ADC1_DR: X0, Y0, X1, Y1, ... (volatile: CAMBIA SOLO) */
static uint16_t capture_x[JOY_CAPTURE_SIZE];                 /* 512 MUESTRAS DE VRX (12 BITS CABEN EN uint16_t) */
static uint16_t capture_y[JOY_CAPTURE_SIZE];                 /* 512 MUESTRAS DE VRY */
static volatile uint16_t last_x = 0U;                        /* ULTIMA LECTURA DE VRX (0..4095) */
static volatile uint16_t last_y = 0U;                        /* ULTIMA LECTURA DE VRY (0..4095) */
static volatile bool capture_request = false;                /* LA PONE joystick_capture_start() (COMANDO adc captura) */
static volatile bool capture_done = false;                   /* LA PONE EL CALLBACK DEL DMA CUANDO LA CAPTURA ESTA LISTA */
static uint32_t sample_rate_hz = JOY_RATE_DEFAULT_HZ;        /* FRECUENCIA DE MUESTREO ACTUAL (20 kHz AL ARRANCAR) */
static volatile bool button_event = false;                   /* BANDERA DEL BOTON: LA PONE EL TIM9, LA BORRA joystick_take_button_event() */
static volatile uint32_t dma_blocks = 0U;                    /* MITADES DE BUFFER QUE LLENO EL DMA (DIAGNOSTICO) */
static volatile uint32_t adc_errors = 0U;                    /* ERRORES DEL ADC RECUPERADOS (DIAGNOSTICO) */

static void     joystick_adc_init(void);                     /* PRIVADA: CONFIGURA EL ADC1 (CR1, CR2, SQR, SMPR) */
static void     joystick_trigger_init(void);                 /* PRIVADA: CONFIGURA EL TIM2 QUE DISPARA EL ADC */
static void     joystick_buttons_init(void);                 /* PRIVADA: PA4 Y PC13 COMO EXTI DE FLANCO DE BAJADA */
static void     joystick_debounce_init(void);                /* PRIVADA: TIM9 DE 30 ms PARA EL ANTIRREBOTE */
static uint32_t joystick_trigger_clock_hz(void);             /* PRIVADA: RELOJ QUE LE LLEGA AL TIM2 */
static int8_t   joystick_axis_dir(uint16_t value, uint32_t invert);  /* PRIVADA: CONVIERTE UNA LECTURA EN -1, 0 O +1 */

/* ================= ARRANQUE ================= */
/* ORDEN: ADC LISTO Y ESPERANDO -> DMA ARMADO -> RECIEN AHI ARRANCO EL TIM2 */
/* ---------------------------------------------------------------------------
 * joystick_init()
 * QUE HACE : Deja funcionando todo lo del joystick: ADC, disparo, botones y
 *            antirrebote.
 * COMO     : Configura el ADC1, el TIM2, el TIM9 y los EXTI; arranca el ADC con DMA
 *            (queda esperando) y por ultimo arranca el TIM2 para que empiece a
 *            disparar.
 * LA LLAMA : app_init().
 * --------------------------------------------------------------------------- */
void joystick_init(void)                                    /* CONFIGURA TODO LO DEL JOYSTICK */
{
    joystick_adc_init();                                     /* 1. ADC1 CON SUS DOS CANALES (TODAVIA SIN DISPARO) */
    joystick_trigger_init();                                 /* 2. TIM2 COMO RELOJ DE MUESTREO (TODAVIA QUIETO) */
    joystick_debounce_init();                                /* 3. TIM9 PARA CONFIRMAR LAS PULSACIONES */
    joystick_buttons_init();                                 /* 4. PINES DEL SW Y DE B1 CON SU EXTI */
    if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_raw, JOY_RAW_SIZE) != HAL_OK) {  /* 5. DMA2_S0: PAR = &ADC1_DR, M0AR = adc_raw, NDTR = 1024, EN = 1; ADC_CR2: DMA = 1, ADON = 1 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    if (HAL_TIM_Base_Start(&htim2) != HAL_OK) {              /* 6. TIM2_CR1, BIT CEN = 1 (SIN _IT: NO HAY INTERRUPCION, SOLO EL PULSO TRGO) */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
}

/* ---------------------------------------------------------------------------
 * joystick_get_x()
 * QUE HACE : Devuelve la ultima lectura de VRX (0..4095).
 * COMO     : Devuelve last_x, que actualizan los callbacks del DMA.
 * LA LLAMA : lcd_show_serial_mode(), stream_send() y el comando adc.
 * --------------------------------------------------------------------------- */
uint16_t joystick_get_x(void)                               /* ULTIMA LECTURA DE VRX */
{
    return last_x;                                           /* ULTIMA LECTURA DE VRX (0..4095) */
}

/* ---------------------------------------------------------------------------
 * joystick_get_y()
 * QUE HACE : Devuelve la ultima lectura de VRY (0..4095).
 * COMO     : Devuelve last_y, que actualizan los callbacks del DMA.
 * LA LLAMA : lcd_show_serial_mode(), stream_send() y el comando adc.
 * --------------------------------------------------------------------------- */
uint16_t joystick_get_y(void)                               /* ULTIMA LECTURA DE VRY */
{
    return last_y;                                           /* ULTIMA LECTURA DE VRY (0..4095) */
}

/* DIRECCION IZQUIERDA/DERECHA COMO LA VE LA PERSONA (CON LOS EJES YA INTERCAMBIADOS) */
/* ---------------------------------------------------------------------------
 * joystick_get_dir_x()
 * QUE HACE : Dice hacia donde esta la palanca a los lados: -1, 0 o +1.
 * COMO     : Como el joystick esta girado, toma la lectura de VRY y la compara con
 *            los umbrales 1000 y 3000.
 * LA LLAMA : joystick_task() (app.c).
 * --------------------------------------------------------------------------- */
int8_t joystick_get_dir_x(void)                             /* DIRECCION IZQ/DER: -1, 0 O +1 */
{
    return joystick_axis_dir((JOY_SWAP_XY != 0U) ? last_y : last_x, JOY_INVERT_X);  /* EL JOYSTICK ESTA GIRADO: IZQ/DER SALE DE VRY */
}

/* DIRECCION ARRIBA/ABAJO COMO LA VE LA PERSONA */
/* ---------------------------------------------------------------------------
 * joystick_get_dir_y()
 * QUE HACE : Dice hacia donde esta la palanca arriba/abajo: -1, 0 o +1.
 * COMO     : Toma la lectura de VRX y la compara con los umbrales 1000 y 3000.
 * LA LLAMA : joystick_task() (app.c).
 * --------------------------------------------------------------------------- */
int8_t joystick_get_dir_y(void)                             /* DIRECCION ARRIBA/ABAJO: -1, 0 O +1 */
{
    return joystick_axis_dir((JOY_SWAP_XY != 0U) ? last_x : last_y, JOY_INVERT_Y);  /* Y ARRIBA/ABAJO SALE DE VRX */
}

/* ---------------------------------------------------------------------------
 * joystick_sw_is_pressed()
 * QUE HACE : Dice si el SW esta oprimido en este momento.
 * COMO     : Lee PA4: 0 = oprimido (el boton cierra a GND).
 * LA LLAMA : Etapas de prueba.
 * --------------------------------------------------------------------------- */
bool joystick_sw_is_pressed(void)                           /* true MIENTRAS EL SW ESTA OPRIMIDO */
{
    return (HAL_GPIO_ReadPin(JOY_SW_PORT, JOY_SW_PIN) == GPIO_PIN_RESET);  /* LEO GPIOA_IDR, BIT 4: 0 = OPRIMIDO (EL SW CIERRA A GND) */
}

/* DEVUELVE true UNA SOLA VEZ POR PULSACION Y BORRA EL AVISO */
/* ---------------------------------------------------------------------------
 * joystick_take_button_event()
 * QUE HACE : Avisa una sola vez por cada pulsacion confirmada.
 * COMO     : Si button_event esta arriba la baja y devuelve true.
 * LA LLAMA : get_next_event() (app.c): si devuelve true es el evento EV_BUTTON.
 * --------------------------------------------------------------------------- */
bool joystick_take_button_event(void)                       /* true UNA VEZ POR CADA PULSACION CONFIRMADA */
{
    if (!button_event) {                                     /* NO HA HABIDO PULSACION CONFIRMADA */
        return false;                                        /* NADA QUE AVISAR */
    }
    button_event = false;                                    /* BAJO LA BANDERA: ESTA PULSACION YA SE ATENDIO */
    return true;                                             /* HUBO PULSACION: ESTO ES EL EVENTO EV_BUTTON */
}

/* ---------------------------------------------------------------------------
 * joystick_to_mv()
 * QUE HACE : Convierte cuentas del ADC a milivoltios.
 * COMO     : Cuentas x 3300 / 4095 (multiplica antes de dividir para no perder
 *            precision).
 * LA LLAMA : La LCD en modo serial, el stream y el comando adc.
 * --------------------------------------------------------------------------- */
uint32_t joystick_to_mv(uint16_t counts)                    /* CONVIERTE CUENTAS DEL ADC A mV */
{
    return ((uint32_t)counts * JOY_VREF_MV) / JOY_ADC_MAX;   /* CUENTAS x 3300 / 4095 = mV (MULTIPLICO ANTES DE DIVIDIR PARA NO PERDER PRECISION) */
}

/* ================= FRECUENCIA DE MUESTREO ================= */
/* EL TIM2 CUENTA A 100 MHz (SIN PRESCALER) Y ES DE 32 BITS:
   PERIODO = 100 000 000 / FRECUENCIA. EJ. 20 kHz -> 5000 CUENTAS */
/* ---------------------------------------------------------------------------
 * joystick_set_rate()
 * QUE HACE : Cambia la frecuencia de muestreo del ADC (100 Hz a 100 kHz).
 * COMO     : Revisa el rango y escribe TIM2_ARR = 100 MHz / Hz - 1; reinicia el
 *            contador.
 * LA LLAMA : cmd_adc() con el comando adc rate HZ.
 * --------------------------------------------------------------------------- */
bool joystick_set_rate(uint32_t hz)                         /* CAMBIA LA FRECUENCIA DE MUESTREO */
{
    if ((hz < JOY_RATE_MIN_HZ) || (hz > JOY_RATE_MAX_HZ)) {  /* SOLO ACEPTO DE 100 Hz A 100 kHz */
        return false;                                        /* FUERA DE RANGO: NO CAMBIO NADA */
    }
    sample_rate_hz = hz;                                     /* GUARDO LA NUEVA FRECUENCIA */
    __HAL_TIM_SET_AUTORELOAD(&htim2, (joystick_trigger_clock_hz() / hz) - 1U);  /* TIM2_ARR = 100 MHz / FRECUENCIA - 1 (CON ARPE = 1 ENTRA AL SIGUIENTE DESBORDE) */
    __HAL_TIM_SET_COUNTER(&htim2, 0U);                       /* TIM2_CNT = 0: EMPIEZO A CONTAR DESDE CERO */
    return true;                                             /* CAMBIO HECHO */
}

/* ---------------------------------------------------------------------------
 * joystick_get_rate()
 * QUE HACE : Devuelve la frecuencia de muestreo actual.
 * COMO     : Devuelve sample_rate_hz.
 * LA LLAMA : Comandos adc y adc datos.
 * --------------------------------------------------------------------------- */
uint32_t joystick_get_rate(void)                            /* DEVUELVE LA FRECUENCIA DE MUESTREO */
{
    return sample_rate_hz;                                   /* FRECUENCIA ACTUAL EN Hz */
}

/* ================= CAPTURA DE 512 MUESTRAS ================= */
/* LA CAPTURA LA HACE EL CALLBACK DEL DMA LA PROXIMA VEZ QUE EL BUFFER SE LLENE */
/* ---------------------------------------------------------------------------
 * joystick_capture_start()
 * QUE HACE : Pide una captura de 512 muestras por canal.
 * COMO     : Baja capture_done y sube capture_request; el callback TC del DMA hace
 *            la copia en la proxima vuelta completa.
 * LA LLAMA : cmd_adc() con el comando adc captura.
 * --------------------------------------------------------------------------- */
void joystick_capture_start(void)                           /* PIDE UNA CAPTURA DE 512 */
{
    capture_done = false;                                    /* TODAVIA NO HAY CAPTURA NUEVA */
    capture_request = true;                                  /* LE AVISO AL CALLBACK DEL DMA QUE GUARDE LA PROXIMA VUELTA COMPLETA */
}

/* ---------------------------------------------------------------------------
 * joystick_capture_ready()
 * QUE HACE : Dice si la captura ya termino.
 * COMO     : Devuelve capture_done.
 * LA LLAMA : commands_capture_finished() y cmd_print_adc_data().
 * --------------------------------------------------------------------------- */
bool joystick_capture_ready(void)                           /* true SI LA CAPTURA YA TERMINO */
{
    return capture_done;                                     /* true CUANDO YA SE LLENARON LOS DOS ARREGLOS */
}

/* ---------------------------------------------------------------------------
 * joystick_capture_x()
 * QUE HACE : Entrega el arreglo de 512 muestras de VRX.
 * COMO     : Devuelve un puntero a capture_x.
 * LA LLAMA : cmd_print_adc_data() (adc datos).
 * --------------------------------------------------------------------------- */
const uint16_t *joystick_capture_x(void)                    /* DEVUELVE EL ARREGLO DE VRX */
{
    return capture_x;                                        /* ARREGLO DE 512 MUESTRAS DE VRX (LO IMPRIME adc datos) */
}

/* ---------------------------------------------------------------------------
 * joystick_capture_y()
 * QUE HACE : Entrega el arreglo de 512 muestras de VRY.
 * COMO     : Devuelve un puntero a capture_y.
 * LA LLAMA : cmd_print_adc_data() (adc datos).
 * --------------------------------------------------------------------------- */
const uint16_t *joystick_capture_y(void)                    /* DEVUELVE EL ARREGLO DE VRY */
{
    return capture_y;                                        /* ARREGLO DE 512 MUESTRAS DE VRY */
}

/* ================= DIAGNOSTICO ================= */
/* SI blocks SIGUE SUBIENDO, EL ADC ESTA VIVO. errors CUENTA LOS RE-ARRANQUES */
/* ---------------------------------------------------------------------------
 * joystick_get_debug()
 * QUE HACE : Entrega contadores para revisar que el ADC este vivo.
 * COMO     : Copia dma_blocks y adc_errors.
 * LA LLAMA : La etapa de prueba del joystick.
 * --------------------------------------------------------------------------- */
void joystick_get_debug(uint32_t *blocks, uint32_t *errors) /* DATOS DE DIAGNOSTICO (LOS USA LA ETAPA DEL JOYSTICK) */
{
    *blocks = dma_blocks;                                    /* MITADES DE BUFFER QUE HA LLENADO EL DMA */
    *errors = adc_errors;                                    /* VECES QUE TOCO REARRANCAR EL ADC */
}

/* ================= INTERRUPCIONES ================= */

/* LOS VECTORES (ADC, DMA2 STREAM 0, EXTI4, EXTI15_10 Y TIM9) ESTAN EN stm32f4xx_it.c.
   AQUI QUEDAN LOS CALLBACKS QUE LA HAL LLAMA DESDE ESOS VECTORES */

/* SI EL ADC TIENE UN OVERRUN (UN DATO NUEVO LLEGO ANTES DE QUE EL DMA GUARDARA
   EL ANTERIOR) O EL DMA REPORTA UN ERROR, EL ADC DEJA DE PEDIR DMA Y LA LECTURA
   SE CONGELA. AQUI LO DETENGO Y LO VUELVO A ARRANCAR, Y CUENTO EL ERROR */
/* ---------------------------------------------------------------------------
 * HAL_ADC_ErrorCallback()
 * QUE HACE : Recupera el ADC si hubo overrun o error del DMA.
 * COMO     : Cuenta el error, detiene ADC y DMA, limpia el estado de la HAL y
 *            vuelve a arrancar igual que al inicio.
 * LA LLAMA : La HAL, desde ADC_IRQHandler o DMA2_Stream0_IRQHandler.
 * --------------------------------------------------------------------------- */
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *hadc)         /* LA LLAMA LA HAL SI EL ADC TIENE UN ERROR */
{
    if (hadc->Instance != ADC1) {                            /* SOLO ATIENDO EL ADC1 */
        return;                                              /* NO ERA EL MIO */
    }
    adc_errors++;                                            /* CUENTO EL ERROR */
    (void)HAL_ADC_Stop_DMA(hadc);                            /* ADC_CR2: ADON = 0 Y DMA = 0; DMA2_S0CR: EN = 0 */
    hadc->State = HAL_ADC_STATE_READY;                       /* BORRO EL ESTADO DE ERROR QUE GUARDA LA HAL */
    hadc->ErrorCode = HAL_ADC_ERROR_NONE;                    /* BORRO EL CODIGO DE ERROR */
    (void)HAL_ADC_Start_DMA(hadc, (uint32_t *)adc_raw, JOY_RAW_SIZE);  /* LO VUELVO A ARRANCAR IGUAL QUE AL INICIO (NDTR = 1024) */
}

/* EL DMA LLENO LA PRIMERA MITAD: LA ULTIMA PAREJA X,Y ESTA AL FINAL DE ESA MITAD */
/* ---------------------------------------------------------------------------
 * HAL_ADC_ConvHalfCpltCallback()
 * QUE HACE : El DMA lleno la primera mitad del buffer: actualiza la ultima lectura.
 * COMO     : Toma las posiciones 510 (X) y 511 (Y) de adc_raw.
 * LA LLAMA : La HAL, desde DMA2_Stream0_IRQHandler (bandera HTIF0).
 * --------------------------------------------------------------------------- */
void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)  /* LA LLAMA LA HAL A LA MITAD DEL BUFFER */
{
    if (hadc->Instance == ADC1) {                            /* ME ASEGURO DE QUE SEA EL ADC1 */
        dma_blocks++;                                        /* UNA MITAD MAS (DIAGNOSTICO) */
        last_x = adc_raw[(JOY_RAW_SIZE / 2U) - 2U];          /* POSICION 510: ULTIMO X DE LA PRIMERA MITAD */
        last_y = adc_raw[(JOY_RAW_SIZE / 2U) - 1U];          /* POSICION 511: ULTIMO Y DE LA PRIMERA MITAD */
    }
}

/* EL DMA LLENO TODO EL BUFFER: 512 PAREJAS NUEVAS. SI HAY CAPTURA PEDIDA,
   SEPARO LOS VALORES INTERCALADOS EN LOS DOS ARREGLOS DE 512 */
/* ---------------------------------------------------------------------------
 * HAL_ADC_ConvCpltCallback()
 * QUE HACE : El DMA lleno todo el buffer: actualiza la lectura y, si se pidio, hace
 *            la captura.
 * COMO     : Toma las posiciones 1022 y 1023; si hay captura pedida separa las 1024
 *            muestras intercaladas en capture_x (pares) y capture_y (impares) y
 *            avisa.
 * LA LLAMA : La HAL, desde DMA2_Stream0_IRQHandler (bandera TCIF0).
 * --------------------------------------------------------------------------- */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)      /* LA LLAMA LA HAL AL FINAL DEL BUFFER */
{
    if (hadc->Instance != ADC1) {                            /* SOLO ATIENDO EL ADC1 */
        return;                                              /* NO ERA EL MIO */
    }
    dma_blocks++;                                            /* UNA MITAD MAS (DIAGNOSTICO) */
    last_x = adc_raw[JOY_RAW_SIZE - 2U];                     /* POSICION 1022: ULTIMO X DEL BUFFER */
    last_y = adc_raw[JOY_RAW_SIZE - 1U];                     /* POSICION 1023: ULTIMO Y DEL BUFFER */
    if (capture_request) {                                   /* ALGUIEN PIDIO adc captura? */
        for (uint32_t i = 0U; i < JOY_CAPTURE_SIZE; i++) {   /* RECORRO LAS 512 PAREJAS */
            capture_x[i] = adc_raw[2U * i];                  /* POSICIONES PARES (0, 2, 4...) = VRX */
            capture_y[i] = adc_raw[(2U * i) + 1U];           /* POSICIONES IMPARES (1, 3, 5...) = VRY */
        }
        capture_request = false;                             /* YA ATENDI EL PEDIDO */
        capture_done = true;                                 /* BANDERA PARA LA FSM (EV_CAPTURE_DONE): CAPTURA LISTA */
    }
}

/* FLANCO DE BAJADA EN EL SW (O EN B1): NO AVISO TODAVIA, PRIMERO ARRANCO EL TIM9.
   SI LLEGAN MAS FLANCOS (REBOTES) MIENTRAS CUENTA, SOLO REINICIO LA CUENTA */
/* ---------------------------------------------------------------------------
 * HAL_GPIO_EXTI_Callback()
 * QUE HACE : Atiende el flanco de bajada del SW (PA4) o de B1 (PC13).
 * COMO     : Guarda cual pin fue, pone TIM9_CNT = 0 y arranca el TIM9 (30 ms). Si
 *            es un rebote, la cuenta vuelve a empezar.
 * LA LLAMA : La HAL, desde EXTI4_IRQHandler o EXTI15_10_IRQHandler.
 * --------------------------------------------------------------------------- */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)              /* LA LLAMA LA HAL CON CADA FLANCO DE BAJADA */
{
    if ((GPIO_Pin == JOY_SW_PIN) || (GPIO_Pin == JOY_B1_PIN)) {  /* SOLO ME INTERESAN EL SW (PA4) Y B1 (PC13) */
        pending_pin = GPIO_Pin;                              /* GUARDO CUAL BOTON FUE */
        __HAL_TIM_SET_COUNTER(&htim9, 0U);                   /* TIM9_CNT = 0: SI ES UN REBOTE, LA CUENTA DE 30 ms VUELVE A EMPEZAR */
        __HAL_TIM_ENABLE(&htim9);                            /* TIM9_CR1, BIT CEN = 1: ARRANCO EL TIM9, EN 30 ms LLEGA SU INTERRUPCION */
    }
}

/* EL TIM9 TERMINO LOS 30 ms: SI EL PIN SIGUE EN 0, LA PULSACION ES REAL.
   LA LLAMA HAL_TIM_PeriodElapsedCallback (main.c); LA HAL YA BORRO LA BANDERA UIF */
/* ---------------------------------------------------------------------------
 * joystick_debounce_elapsed()
 * QUE HACE : Termina el antirrebote: decide si la pulsacion fue real.
 * COMO     : Apaga el TIM9 y lee el pin: si sigue en 0 despues de 30 ms levanta
 *            button_event.
 * LA LLAMA : HAL_TIM_PeriodElapsedCallback (main.c) cuando desborda el TIM9.
 * --------------------------------------------------------------------------- */
void joystick_debounce_elapsed(void)                        /* LA LLAMA EL CALLBACK DEL TIM9 A LOS 30 ms */
{
    GPIO_TypeDef *port;                                      /* PUERTO DEL BOTON QUE SE OPRIMIO */

    __HAL_TIM_DISABLE(&htim9);                               /* TIM9_CR1, BIT CEN = 0: UNA SOLA CUENTA (ONE-SHOT) */
    port = (pending_pin == JOY_B1_PIN) ? JOY_B1_PORT : JOY_SW_PORT;  /* B1 ESTA EN EL PUERTO C, EL SW EN EL A */
    if (HAL_GPIO_ReadPin(port, pending_pin) == GPIO_PIN_RESET) {  /* LEO EL IDR DEL PUERTO: SI SIGUE EN 0 DESPUES DE 30 ms, NO FUE UN REBOTE */
        button_event = true;                                 /* PULSACION CONFIRMADA: BANDERA PARA LA FSM */
    }
}

/* HAL_ADC_Init() LLAMA SOLA ESTA FUNCION: RELOJES, PINES, DMA Y NVIC */
/* ---------------------------------------------------------------------------
 * HAL_ADC_MspInit()
 * QUE HACE : Prepara lo que el ADC1 necesita alrededor: relojes, pines, DMA y NVIC.
 * COMO     : Prende ADC1, GPIOA y DMA2; PA0/PA1 en modo analogico; DMA2 Stream0
 *            canal 0 circular de 16 bits; habilita DMA2_Stream0_IRQn y ADC_IRQn.
 * LA LLAMA : La HAL, sola, desde HAL_ADC_Init().
 * --------------------------------------------------------------------------- */
void HAL_ADC_MspInit(ADC_HandleTypeDef *hadc)               /* CONFIGURA RELOJES, PINES, DMA Y NVIC DEL ADC */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA LOS PINES, TODO EN CERO */

    if (hadc->Instance != ADC1) {                            /* SOLO CONFIGURO EL ADC1 */
        return;                                              /* NO ERA EL MIO */
    }

    /* 1. RELOJES: ADC1, PUERTO A Y DMA2 */
    __HAL_RCC_ADC1_CLK_ENABLE();                             /* RCC_APB2ENR, BIT ADC1EN = 1: RELOJ DEL ADC1 */
    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: RELOJ DEL PUERTO A */
    __HAL_RCC_DMA2_CLK_ENABLE();                             /* RCC_AHB1ENR, BIT DMA2EN = 1: RELOJ DEL DMA2 (EL ADC1 SOLO PUEDE USAR EL DMA2) */

    /* 2. PA0 Y PA1 EN MODO ANALOGICO */
    gpio.Pin  = GPIO_PIN_0 | GPIO_PIN_1;                     /* PA0 = VRX (ADC1_IN0), PA1 = VRY (ADC1_IN1) */
    gpio.Mode = GPIO_MODE_ANALOG;                            /* GPIOA_MODER = 11 (ANALOGICO): DESCONECTA LA PARTE DIGITAL DEL PIN */
    gpio.Pull = GPIO_NOPULL;                                 /* GPIOA_PUPDR = 00: UNA RESISTENCIA INTERNA CAMBIARIA EL VOLTAJE QUE MIDO */
    HAL_GPIO_Init(GPIOA, &gpio);                             /* LA HAL ESCRIBE MODER Y PUPDR */

    /* 3. DMA: EN EL F411 EL ADC1 ESTA EN EL DMA2, STREAM 0, CANAL 0.
       HALF WORD PORQUE CADA RESULTADO ES DE 12 BITS, Y CIRCULAR PARA QUE NUNCA PARE */
    hdma_adc1.Instance                 = DMA2_Stream0;       /* TABLA DE DMA DEL MANUAL: ADC1 ESTA EN EL DMA2, STREAM 0 */
    hdma_adc1.Init.Channel             = DMA_CHANNEL_0;      /* DMA2_S0CR, BITS CHSEL = 000: CANAL 0 (ADC1) */
    hdma_adc1.Init.Direction           = DMA_PERIPH_TO_MEMORY;  /* DMA2_S0CR, BITS DIR = 00: DEL ADC1_DR A LA MEMORIA */
    hdma_adc1.Init.PeriphInc           = DMA_PINC_DISABLE;   /* DMA2_S0CR, BIT PINC = 0: SIEMPRE LEE DE ADC1_DR */
    hdma_adc1.Init.MemInc              = DMA_MINC_ENABLE;    /* DMA2_S0CR, BIT MINC = 1: EN MEMORIA AVANZA UNA POSICION POR DATO */
    hdma_adc1.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;  /* DMA2_S0CR, BITS PSIZE = 01: LEE 16 BITS DEL ADC */
    hdma_adc1.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;  /* DMA2_S0CR, BITS MSIZE = 01: GUARDA 16 BITS (uint16_t) */
    hdma_adc1.Init.Mode                = DMA_CIRCULAR;       /* DMA2_S0CR, BIT CIRC = 1: AL LLEGAR A 1024 VUELVE A EMPEZAR SOLO */
    hdma_adc1.Init.Priority            = DMA_PRIORITY_HIGH;  /* DMA2_S0CR, BITS PL = 10: PRIORIDAD ALTA PARA NO PERDER DATOS */
    hdma_adc1.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;  /* DMA2_S0FCR, BIT DMDIS = 0: MODO DIRECTO, SIN FIFO */
    if (HAL_DMA_Init(&hdma_adc1) != HAL_OK) {                /* LA HAL ESCRIBE DMA2_S0CR Y DMA2_S0FCR */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    __HAL_LINKDMA(hadc, DMA_Handle, hdma_adc1);              /* UNO EL ADC CON SU DMA (hadc1.DMA_Handle APUNTA A hdma_adc1) */

    /* 4. NVIC: AVISOS DE MITAD Y FINAL DEL DMA, Y LA INTERRUPCION DEL ADC PARA EL OVERRUN */
    HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 1, 0);           /* NVIC: PRIORIDAD 1 (LA MAS ALTA QUE USO) PARA EL DMA DEL ADC */
    HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);                   /* NVIC_ISER: HABILITO LA LINEA DMA2_Stream0 */
    HAL_NVIC_SetPriority(ADC_IRQn, 1, 0);                    /* NVIC: PRIORIDAD 1 PARA EL ADC (OVERRUN) */
    HAL_NVIC_EnableIRQ(ADC_IRQn);                            /* NVIC_ISER: HABILITO LA LINEA ADC */
}

/* ================= FUNCIONES PRIVADAS ================= */

/* ADC1: 12 BITS, DOS CANALES (SCAN), UNA CONVERSION DE LOS DOS POR CADA PULSO DEL TIM2.
   ExternalTrigConv = EXTSEL (QUIEN DISPARA) Y ExternalTrigConvEdge = EXTEN (CON QUE FLANCO) */
/* ---------------------------------------------------------------------------
 * joystick_adc_init()
 * QUE HACE : Configura el ADC1: 12 bits, 2 canales, disparado por el TIM2.
 * COMO     : Escribe ADC_CCR (reloj / 4), CR1 (12 bits, SCAN), CR2 (EXTEN = subida,
 *            EXTSEL = TIM2_TRGO, DMA, DDS), SQR1 (2 conversiones), SQR3 (canal 0 y
 *            canal 1) y SMPR2 (56 ciclos).
 * LA LLAMA : joystick_init().
 * --------------------------------------------------------------------------- */
static void joystick_adc_init(void)                         /* CONFIGURA EL ADC1 */
{
    ADC_ChannelConfTypeDef channel = {0};                    /* ESTRUCTURA PARA CADA CANAL (SQR Y SMPR), TODO EN CERO */

    hadc1.Instance                   = ADC1;                 /* EL HANDLE APUNTA A LOS REGISTROS DEL ADC1 (EL UNICO DEL F411, BASE 0x40012000) */
    hadc1.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV4;  /* ADC_CCR, BITS ADCPRE = 01: 100 MHz / 4 = 25 MHz (MAXIMO 36 MHz) */
    hadc1.Init.Resolution            = ADC_RESOLUTION_12B;   /* ADC_CR1, BITS RES = 00: 12 BITS -> 0..4095 */
    hadc1.Init.ScanConvMode          = ENABLE;               /* ADC_CR1, BIT SCAN = 1: CONVIERTE VARIOS CANALES SEGUIDOS */
    hadc1.Init.ContinuousConvMode    = DISABLE;              /* ADC_CR2, BIT CONT = 0: NO CONVIERTE SOLO, ESPERA EL DISPARO DEL TIM2 */
    hadc1.Init.DiscontinuousConvMode = DISABLE;              /* ADC_CR1, BIT DISCEN = 0: LA SECUENCIA NO SE PARTE EN PEDAZOS */
    hadc1.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_RISING;  /* ADC_CR2, BITS EXTEN = 01: DISPARO EXTERNO CON FLANCO DE SUBIDA */
    hadc1.Init.ExternalTrigConv      = ADC_EXTERNALTRIGCONV_T2_TRGO;  /* ADC_CR2, BITS EXTSEL = 0110: EL DISPARO ES EL TRGO DEL TIM2 */
    hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;  /* ADC_CR2, BIT ALIGN = 0: RESULTADO EN LOS BITS 11..0 DE ADC_DR */
    hadc1.Init.NbrOfConversion       = 2U;                   /* ADC_SQR1, BITS L = 0001: 2 CONVERSIONES EN LA SECUENCIA (VRX Y VRY) */
    hadc1.Init.DMAContinuousRequests = ENABLE;               /* ADC_CR2, BIT DDS = 1: SIGUE PIDIENDO DMA SIEMPRE (NECESARIO CON DMA CIRCULAR) */
    hadc1.Init.EOCSelection          = ADC_EOC_SEQ_CONV;     /* ADC_CR2, BIT EOCS = 0: EOC AL FINAL DE LA SECUENCIA */
    if (HAL_ADC_Init(&hadc1) != HAL_OK) {                    /* LA HAL ESCRIBE ADC_CCR, CR1, CR2 Y SQR1 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }

    /* 56 CICLOS DE MUESTREO: (56 + 12) / 25 MHz = 2.7 us POR CANAL -> 5.4 us LOS DOS.
       ALCANZA PARA MUESTREAR HASTA ~180 kHz (EL MAXIMO PERMITIDO ES 100 kHz) */
    channel.Channel      = ADC_CHANNEL_0;                    /* ADC_SQR3, BITS SQ1 = 0: LA PRIMERA CONVERSION ES EL CANAL 0 (PA0 = VRX) */
    channel.Rank         = 1U;                               /* RANGO 1 = PRIMERO EN LA SECUENCIA */
    channel.SamplingTime = ADC_SAMPLETIME_56CYCLES;          /* ADC_SMPR2, BITS SMP0 = 011: 56 CICLOS DE MUESTREO */
    if (HAL_ADC_ConfigChannel(&hadc1, &channel) != HAL_OK) {  /* LA HAL ESCRIBE SQR3 Y SMPR2 PARA EL CANAL 0 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    channel.Channel = ADC_CHANNEL_1;                         /* ADC_SQR3, BITS SQ2 = 1: LA SEGUNDA CONVERSION ES EL CANAL 1 (PA1 = VRY) */
    channel.Rank    = 2U;                                    /* RANGO 2 = SEGUNDO (ADC_SMPR2, BITS SMP1 = 011, LOS MISMOS 56 CICLOS) */
    if (HAL_ADC_ConfigChannel(&hadc1, &channel) != HAL_OK) {  /* LA HAL ESCRIBE SQR3 Y SMPR2 PARA EL CANAL 1 */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
}

/* TIM2 SOLO COMO "RELOJ DE MUESTREO": EN CADA UPDATE SACA UN PULSO POR TRGO.
   NO TIENE PIN NI INTERRUPCION */
/* ---------------------------------------------------------------------------
 * joystick_trigger_init()
 * QUE HACE : Configura el TIM2 como reloj de muestreo del ADC.
 * COMO     : PSC = 0, ARR = 100 MHz / 20 kHz - 1 = 4999 y MMS = 010 (cada desborde
 *            manda un pulso TRGO). Sin interrupcion ni pin.
 * LA LLAMA : joystick_init().
 * --------------------------------------------------------------------------- */
static void joystick_trigger_init(void)                     /* CONFIGURA EL TIM2 */
{
    TIM_MasterConfigTypeDef master = {0};                    /* ESTRUCTURA PARA EL MODO MAESTRO (TIM2_CR2 Y SMCR), TODO EN CERO */

    __HAL_RCC_TIM2_CLK_ENABLE();                             /* RCC_APB1ENR, BIT TIM2EN = 1: RELOJ DEL TIM2 (BUS APB1, LE LLEGAN 100 MHz) */
    htim2.Instance               = TIM2;                     /* EL HANDLE APUNTA AL TIM2 (32 BITS, BASE 0x40000000) */
    htim2.Init.Prescaler         = 0U;                       /* TIM2_PSC = 0: EL CONTADOR AVANZA A 100 MHz */
    htim2.Init.CounterMode       = TIM_COUNTERMODE_UP;       /* TIM2_CR1, BIT DIR = 0: CUENTA HACIA ARRIBA */
    htim2.Init.Period            = (joystick_trigger_clock_hz() / sample_rate_hz) - 1U;  /* TIM2_ARR = 100 000 000 / 20 000 - 1 = 4999: UN DESBORDE CADA 50 us (20 kHz) */
    htim2.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;   /* TIM2_CR1, BITS CKD = 00: SIN DIVISION EXTRA */
    htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;  /* TIM2_CR1, BIT ARPE = 1: SI CAMBIO LA FRECUENCIA, ENTRA AL TERMINAR EL PERIODO */
    if (HAL_TIM_Base_Init(&htim2) != HAL_OK) {               /* LA HAL ESCRIBE PSC, ARR Y CR1 (TODAVIA NO ARRANCA) */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    master.MasterOutputTrigger = TIM_TRGO_UPDATE;            /* TIM2_CR2, BITS MMS = 010: CADA UPDATE (DESBORDE) SACA UN PULSO POR TRGO */
    master.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;  /* TIM2_SMCR, BIT MSM = 0: NO SINCRONIZA CON OTROS TIMERS */
    if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &master) != HAL_OK) {  /* LA HAL ESCRIBE MMS EN TIM2_CR2 Y MSM EN TIM2_SMCR */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
}

/* PA4 (SW) Y PC13 (B1) COMO EXTI EN FLANCO DE BAJADA */
/* ---------------------------------------------------------------------------
 * joystick_buttons_init()
 * QUE HACE : Configura PA4 (SW) y PC13 (B1) con interrupcion en flanco de bajada.
 * COMO     : Prende GPIOA, GPIOC y SYSCFG; conecta EXTI4 al puerto A y EXTI13 al
 *            puerto C; habilita las lineas en el NVIC.
 * LA LLAMA : joystick_init().
 * --------------------------------------------------------------------------- */
static void joystick_buttons_init(void)                     /* CONFIGURA PA4 Y PC13 */
{
    GPIO_InitTypeDef gpio = {0};                             /* ESTRUCTURA DE LA HAL PARA LOS PINES, TODO EN CERO */

    __HAL_RCC_GPIOA_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOAEN = 1: PUERTO A (SW EN PA4) */
    __HAL_RCC_GPIOC_CLK_ENABLE();                            /* RCC_AHB1ENR, BIT GPIOCEN = 1: PUERTO C (B1 EN PC13) */
    __HAL_RCC_SYSCFG_CLK_ENABLE();                           /* RCC_APB2ENR, BIT SYSCFGEN = 1: LOS REGISTROS EXTICR ESTAN EN EL SYSCFG */

    gpio.Pin  = JOY_SW_PIN;                                  /* PA4 = SW DEL JOYSTICK */
    gpio.Mode = GPIO_MODE_IT_FALLING;                        /* MODER = 00 (ENTRADA), SYSCFG_EXTICR2: EXTI4 = PUERTO A, EXTI_IMR4 = 1, EXTI_FTSR4 = 1 (BAJADA) */
    gpio.Pull = GPIO_NOPULL;                                 /* PUPDR = 00: LA PULL-UP ES LA DE 10 kOhm DEL CIRCUITO RC */
    HAL_GPIO_Init(JOY_SW_PORT, &gpio);                       /* LA HAL ESCRIBE MODER, PUPDR, SYSCFG_EXTICR2, EXTI_IMR Y EXTI_FTSR */

    gpio.Pin  = JOY_B1_PIN;                                  /* PC13 = BOTON AZUL B1 (MISMO MODO) */
    gpio.Pull = GPIO_NOPULL;                                 /* PUPDR = 00: LA NUCLEO YA TRAE LA PULL-UP DE B1 */
    HAL_GPIO_Init(JOY_B1_PORT, &gpio);                       /* SYSCFG_EXTICR4: EXTI13 = PUERTO C; EXTI_IMR13 = 1, EXTI_FTSR13 = 1 */

    HAL_NVIC_SetPriority(EXTI4_IRQn, 2, 0);                  /* NVIC: PRIORIDAD 2 PARA EXTI4 (SW) */
    HAL_NVIC_EnableIRQ(EXTI4_IRQn);                          /* NVIC_ISER: HABILITO LA LINEA EXTI4 */
    HAL_NVIC_SetPriority(EXTI15_10_IRQn, 2, 0);              /* NVIC: PRIORIDAD 2 PARA EXTI15_10 (B1) */
    HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);                      /* NVIC_ISER: HABILITO LAS LINEAS EXTI10..15 */
}

/* TIM9 EN APB2 (100 MHz): CUENTA A 10 kHz Y SE DESBORDA A LOS 30 ms.
   NO LO ARRANCO AQUI: LO ARRANCA LA EXTI DEL BOTON */
/* ---------------------------------------------------------------------------
 * joystick_debounce_init()
 * QUE HACE : Configura el TIM9 para contar 30 ms (sin arrancarlo).
 * COMO     : PSC = 9999 (10 kHz), ARR = 299; borra UIF, prende UIE y habilita su
 *            interrupcion en el NVIC.
 * LA LLAMA : joystick_init().
 * --------------------------------------------------------------------------- */
static void joystick_debounce_init(void)                    /* CONFIGURA EL TIM9 */
{
    __HAL_RCC_TIM9_CLK_ENABLE();                             /* RCC_APB2ENR, BIT TIM9EN = 1: RELOJ DEL TIM9 (APB2, 100 MHz) */
    htim9.Instance               = TIM9;                     /* EL HANDLE APUNTA AL TIM9 (16 BITS, BASE 0x40014000) */
    htim9.Init.Prescaler         = (HAL_RCC_GetPCLK2Freq() / JOY_TIM9_TICK_HZ) - 1U;  /* TIM9_PSC = 100 MHz / 10 kHz - 1 = 9999: UNA CUENTA CADA 0.1 ms */
    htim9.Init.CounterMode       = TIM_COUNTERMODE_UP;       /* TIM9_CR1, BIT DIR = 0: CUENTA HACIA ARRIBA */
    htim9.Init.Period            = (JOY_DEBOUNCE_MS * (JOY_TIM9_TICK_HZ / 1000U)) - 1U;  /* TIM9_ARR = 30 ms x 10 CUENTAS/ms - 1 = 299 */
    htim9.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;   /* TIM9_CR1, BITS CKD = 00: SIN DIVISION EXTRA */
    htim9.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;  /* TIM9_CR1, BIT ARPE = 0: EL PERIODO NO CAMBIA */
    if (HAL_TIM_Base_Init(&htim9) != HAL_OK) {               /* LA HAL ESCRIBE PSC, ARR Y CR1 Y GENERA UN UPDATE (UG) PARA CARGARLOS */
        Error_Handler();                                     /* SI FALLA, ME DETENGO */
    }
    __HAL_TIM_CLEAR_FLAG(&htim9, TIM_FLAG_UPDATE);           /* TIM9_SR, BIT UIF = 0: EL UPDATE DE LA HAL LA DEJO EN 1, LA BORRO */
    __HAL_TIM_ENABLE_IT(&htim9, TIM_IT_UPDATE);              /* TIM9_DIER, BIT UIE = 1: INTERRUPCION AL DESBORDAR (CEN SE PONE EN LA EXTI) */
    HAL_NVIC_SetPriority(TIM1_BRK_TIM9_IRQn, 2, 0);          /* NVIC: PRIORIDAD 2, IGUAL QUE LAS EXTI */
    HAL_NVIC_EnableIRQ(TIM1_BRK_TIM9_IRQn);                  /* NVIC_ISER: HABILITO LA LINEA TIM1_BRK_TIM9 */
}

/* EL TIM2 ESTA EN APB1 (50 MHz, DIVIDIDO EN 2): LOS TIMERS DE APB1 VAN AL DOBLE = 100 MHz */
/* ---------------------------------------------------------------------------
 * joystick_trigger_clock_hz()
 * QUE HACE : Calcula cuantos Hz le llegan al TIM2.
 * COMO     : Lee PCLK1 (50 MHz) y como APB1 esta dividido en 2 devuelve el doble:
 *            100 MHz.
 * LA LLAMA : joystick_trigger_init() y joystick_set_rate().
 * --------------------------------------------------------------------------- */
static uint32_t joystick_trigger_clock_hz(void)             /* DEVUELVE EL RELOJ QUE LE LLEGA AL TIM2 */
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();                 /* FRECUENCIA DEL BUS APB1 (PCLK1 = 50 MHz) */

    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {  /* LEO LOS BITS PPRE1 DE RCC_CFGR: SI APB1 NO ESTA DIVIDIDO... */
        return pclk1;                                        /* ...EL TIMER RECIBE EL MISMO RELOJ */
    }
    return 2U * pclk1;                                       /* APB1 ESTA DIVIDIDO EN 2: LOS TIMERS DE APB1 VAN AL DOBLE (100 MHz) */
}

/* CONVIERTE UNA LECTURA EN -1, 0 O +1 */
/* ---------------------------------------------------------------------------
 * joystick_axis_dir()
 * QUE HACE : Convierte una lectura del ADC en una direccion.
 * COMO     : Si se pide, voltea el eje (4095 - valor); menor a 1000 = -1, mayor a
 *            3000 = +1, en medio = 0 (zona muerta).
 * LA LLAMA : joystick_get_dir_x() y joystick_get_dir_y().
 * --------------------------------------------------------------------------- */
static int8_t joystick_axis_dir(uint16_t value, uint32_t invert) /* CONVIERTE UNA LECTURA EN -1, 0 O +1 */
{
    if (invert != 0U) {                                      /* SI EL EJE QUEDO AL REVES... */
        value = (uint16_t)(JOY_ADC_MAX - value);             /* ...LO VOLTEO: 0 PASA A 4095 Y AL REVES */
    }
    if (value < JOY_LOW_LIMIT) {                             /* MENOR A 1000 (~0.8 V): PALANCA A UN LADO */
        return -1;                                           /* DIRECCION -1 */
    }
    if (value > JOY_HIGH_LIMIT) {                            /* MAYOR A 3000 (~2.4 V): PALANCA AL OTRO LADO */
        return 1;                                            /* DIRECCION +1 */
    }
    return 0;                                                /* ENTRE 1000 Y 3000: ZONA MUERTA, PALANCA AL CENTRO */
}

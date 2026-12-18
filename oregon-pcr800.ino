/*
 * ===================================
 *      Emulador Oregon V3 PCR800 
 * ===================================
 * Autor:   Víctor García Carbonell
 * Versión: 1.0
 * Fecha:   Octubre 2026
 *
 * Hardware:
 *      Micro:
 *           Con enable_opt: probado con Atmega328pb (Puede funcionar con otros Atmegas similares)
 *           Sin enable_opt: cualquier arduino.
 *      Emisor 433Mhz:
 *           FS1000A
 *          
 * Este proyecto incorpora código derivado de:
 *      Lars Wessels (2021), bajo licencia MIT.
 *      Copyright (c) 2021 Lars Wessels
 *      El código original ha sido modificado, mejorado, adaptado como código para este proyecto.
 * 
 * Licencia de este proyecto:
 *      Copyright (c) 2026 Víctor García Carbonell
 *      Licencia: MIT
 * ============================================================
 */

//Modo del programa
    // Tipos de programa:
        // mod_program = 0 :
            // Emula el 100% el sensor original de Oregon
            // Habilita el modo de sync durante 30m (como los sensores reales), lo que permite a los receptores de Oregon originales conectarse a ese sensor realizando un "SEARCH", sin tener que realizarles un reseteo cuando el (rolling code) cambia. 
            // El rolling code es aleatorio (como los sensores reales).
            // Inconvenientes: si la batería, corriente del arduino se para, los receptores originales de Oregon perderán la señal ya que habrá cambiado el "rolling code" y se necesitará realizar un "Search" dentro de los primeros 30m desde el reinicio/encendido.
        // mod_program = 1 : (Recomendado)
            // Habilita el modo de sync durante 30m (como los sensores reales), lo que permite a los receptores de Oregon originales conectarse a ese sensor realizando un "SEARCH", sin tener que realizarles un reseteo cuando el (rolling code) cambia. 
            // El rolling code será "fijo" (Modificar el rcode). En caso de varios dispositivos con el mismo "Identificador del dispositivo (sensor_id)" y mismo canal, modificarlo para evitar colisiones.
            // Ventaja: en caso de que se apague el arduino o se resetee, los receptores Oregon originales volverán a detectar el sensor sin necesidad de darle al "Search" o realizar alguna acción sobre este.
        // mod_program = 2 :
            // Modo de sync siempre activo, por lo que cualquier receptor Original de Oregon ("con el SEARCH") podrá registrarlo en cualquier momento.
            // El rolling code será "fijo" (Modificar el rcode). En caso de varios dispositivos con el mismo "Identificador del dispositivo (sensor_id)" y mismo canal, modificarlo para evitar colisiones.
            // Inconveniente: Si tienes varios sensores del mismo tipo (sensor_id, Channel), cuando el receptor Original busque "con el SEARCH", puede que se sincronice con otro sensor 
        // mod_program = 3 :
            // Modo sync siempre desactivado
            // El rolling code será "fijo" y se establece en el apartado de "Variables de emulación del sensor"
            // Inconveniente: si por algún casual cambia el rolling code, necesitarás realizar un reset de el receptor Oregon original para que detecte el sensor, no servirá con un "Search".
        // mod_program = 4 (No recomendado):
            // Modo sync desactivado.
            // EL rolling code es aleatorio.
            // NO TIENE NINGUNA VENTAJA, TODO SON INCONVENIENTES
static int mod_program = 1;

//Optimización de consumo del arduino (Probado con atmega328pb "consumo en reposo de 0.003mA")
    //SOLO HABILITAR cuando atmega328pb o similares tengan un oscilador de 32.768 khz (Conectado a XTAL1,2)
    //Este se utiliza tanto para la suspensión como para la generación de los pulsos manchester de manera estable y sin calibrar.
    #define enable_opt //Comentar para deshabilitar la optimización
        //No se recomienda el uso de osciladores internos para la generación de los pulsos manchester, ya que pequeñas variaciones de tensión o temperatura pueden sacar de rango la duración de los periodos de HIGH, LOW de manchester.
    #ifdef enable_opt
        //Librería de optimización
        #include "LowPower.h"
    #endif

// Variable de los pines del emisor RF433 OOK y led
    #define RF433_TX_PIN 8 // Pin de salida de datos hacia el emisor RF433
    #define RF433_VCC 7 // Pin VCC del emisor
    #define LED_PIN 5 // Pin del led que indica la emisión y errores

//Variables del mensaje a emitir
    #define V3_PAYLOAD_NIBBLES 18 //Nibbles del payload
    #define V3_TX_BYTES 15

    //Modificar solo si no se usa la optimización
    #ifndef enable_opt
        //Modifica la duración de los periodos de HIGH, LOW de la codificación de manchester.
        //Es útil si el oscilador utilizado no está calibrado o requiere un pequeño ajuste para que el receptor original lo reciba
        #define V3_PULSE_LENGHT_US 488.5  // El receptor original suele aceptar valores entre 487,7 y 489 µs. (Modificar hasta que el receptor capte el sensor).
        #define V3_PULSE_PLUS 20 //Modifica la longitud de los pulsos HIGH, LOW (Puede ser prescindible). Intenta emular el comportamiento visto en un oscilador de un sensor original.
    #endif

// Variables de emulación del sensor
    #define V3_CHANNEL 0 // Canal del sensor (max 15) "default 0"
    float V3_TX_INTERVAL_SECS = 47; //Tiempo de emisión del sensor "PCR800 --> 47"
    #define sensor_id 0x2914 // Identificador del dispositivo
    uint8_t rcode = 0x25; // Rolling Code: solo modificar el valor cuando el mod_program sea 1,2,3 (Máximo 0xFF)

//Detección de batería baja
static int check_voltaje_batery = 1;
    // 0 --> Deshabilitado (Indicara que la batería está siempre OK)
    // 1 --> Habilitado
    static float vol_low = 2.7; //Establece cuando indicará batería baja (En este caso de los sensores originales es 2.7 v)
    static float vol_calibrate = 0; //Se utiliza para calibrar la referencia interna del arduino al leer el VCC y que coincida con el voltaje real de la batería

// Variables de depuración (Comentarlas para deshabilitarlas). Habilitar solo para testeos (ya que pueden probocar pequeños delays) 
    //#define REGUISTRO_SERIAL
    //#define DEBUG_PAYLOAD
    //#define DEBUG_INC

//Variables del sensor, estas aumentaran si el DEBUG_INC esta activo.
    // Precipitaciones totales del sensor (inch)
    float p_total = 000.000; // LLuvia total inicial, el sensor original utiliza 6 nibbles para indicarlo (valor por defecto 000.000). La milesima de inch, si el valor no es 0, las estaciones originales hacen un redondeo al alza.
// Ratio de lluvia en (inch/h)
    // Tras el analisis de las mediciones con el sensor PCR800, he detectado que el valor máximo de ratio de lluvia que da es cercano a (28.80 inch/h), aunque el protocolo soporte más.
    float p_hourly = 00.00;

// Estado de la batería del sensor (Default)
    uint8_t battery_status = 0 ;// 0 OK, 1 LOW
    float battery_voltaje = 0;

// Limitador de valores de p_total y p_hourly (evita valores fuera de rango del protocolo Oregon V3)
    #define ENABLE_OREGON_V3_CLAMP // Comenta para deshabilitar el limitador de valores de p_total y p_hourly

// Variables del programa
    #ifdef enable_opt
        //Variables de tiempo
        uint32_t V3_TX_INTERVAL_CYCLES = 0; //Tiempo entre emisiones en ciclos de reloj
        uint32_t temp_transmi_cycles = 0; //Tiempo restante en ciclos hasta la siguiente emisión
        uint32_t total_time = 0;
        uint32_t passed_time = 0;
        //Variables de la ISR
        volatile uint32_t trans_time = 0;
        volatile uint8_t timer2_tick = 0;
        //Otras variables
        volatile uint8_t started_transmision = 0;
        uint32_t trans_cycles = 0;
        uint8_t now_sleep = 0;
        uint8_t min_time_sleep = 15; //Indica el tiempo (ms) minimo en el que el arduino se dormera
        uint32_t min_cycles_sleep = (uint32_t)(min_time_sleep * 32.768f + 0.5f);

        //Diccionario de las variables de ajuste del timer2
        typedef struct
        {
            uint8_t  prescaler_bits;
            uint8_t  ocr2a;
            uint32_t nominal_cycles;
        } Timer2Window;
        Timer2Window window = {0,0,0};
        uint8_t last_prescaler_bits = 0;
        uint8_t last_ocr2a = 0;

    #else
        //Variables de tiempo
        float overflows = 0;
        float real_time = 0;
        float beat = 0;
        uint32_t txMicros;
        uint32_t last_millis_trans = 0;
        uint32_t V3_TX_INTERVAL_MSECS_TEMP = 0;
        uint32_t V3_TX_INTERVAL_MSECS = 0;
        bool first_tx = true;
    #endif

    //Variables por defecto
    uint32_t disable_sync_check = 0;
    uint8_t pair_mode = 0;
    uint32_t time_stop_sync = 30UL * 60UL * 1000UL; // Tiempo en el que el modo sync se desactivará (30min por defecto en todos los sensores)
    uint8_t type_pairmode = 0;
    uint8_t error = 0;

// -----------------------------------------------------
//Funciones de emulación del protocolo Oregon V3
// -----------------------------------------------------
// calculate a bitwise crc8 ccitt checksum
uint8_t crc8_checksum_v3(uint8_t *payload, uint8_t payloadNibbles) {
    uint8_t crc = 0x00;  // crc8 init value

    // iterate over nibbles with sensor payload including a trailing iteration
    for (uint8_t i = 7; i <= (payloadNibbles + 7); i++) {
        if (i < (payloadNibbles + 7)) {
          if ((i % 2) == 0)
              crc ^= payload[i/2] >> 4;
          else
              crc ^= (payload[i/2] & 0x0F);
        }
        for (uint8_t j = 0; j < 4; j++) {
            if (crc & 0x80)
                crc = (crc << 1) ^ 0x07;
            else 
                crc <<= 1;
        }
    }
    
    // nibbles need to be swapped (LSD)
    return ((crc & 0x0F) << 4) | ((crc & 0xF0) >> 4);
}

// Esta función se utiliza para esperar entre pulsos de 488us
#ifdef enable_opt
    static void wait_timer2_488us(void) { 
        timer2_tick = 0; 
        while (!timer2_tick) { 
            // Espera activa hasta la siguiente interrupción 
        } 
    }
#endif

// calculate the Oregon V3 checksum
// based on https://github.com/merbanan/rtl_433/blob/master/src/devices/oregon_scientific.c
uint8_t oregon_checksum_v3(uint8_t *payload, int payloadNibbles) {
    uint8_t checksum;
  
    // remove sync byte '0xA' from first sensor data nibble
    checksum = (payload[3] & 0xF);

    // nibbles used for simple checksum (sum of nibbles)
    // 4 (sensor id) + 1 (V3_CHANNEL) + 2 (rolling code) + 1 (flag) + payloadNibbles
    for (uint8_t i = 4; i < ((28 + payloadNibbles*4) / 8); i++)
        checksum += (payload[i] >> 4) + (payload[i] & 0xF);

    if ((payloadNibbles % 2) == 0)
        checksum += payload[((28 + payloadNibbles*4)/8)] >> 4;

    return ((checksum & 0x0F) << 4) | ((checksum & 0xF0) >> 4);
}

// Send a single byte as a series of Manchester encoded RF pulses.
// Bit order: 4..7 followed by 0..3.
//
// With enable_opt:
//   HIGH/LOW duration = 488.28125 us
//   Timer2 provides the timing from the 32.768 kHz crystal.
//
// Without enable_opt:
//   Original micros()/delayMicroseconds() timing is used.
//

void manchester_encode_v3(uint8_t txByte){
    uint8_t bitMask = 0;

    // Send 8 bits of data
    for (uint8_t i = 0; i < 8; i++)    {
        #ifndef enable_opt
            txMicros += (uint32_t)(V3_PULSE_LENGHT_US * 2);
            int32_t diff = (int32_t)(txMicros - micros());
            if (diff > 0)
                delayMicroseconds((unsigned int)diff);
        #endif

        // Send bit 4..7 first, followed by bit 0..3
        if (!bitMask)
            bitMask = 0x10;          // start with bit 4
        else if (bitMask == 0x80)
            bitMask = 0x01;          // jump from bit 7 to bit 0
        else
            bitMask <<= 1;            // next bit

        // High bit = ON-to-OFF
        // Low bit  = OFF-to-ON
        uint8_t level = (txByte & bitMask) ? HIGH : LOW;

        digitalWrite(RF433_TX_PIN, level);

        #ifdef enable_opt
            // First half of Manchester bit
            wait_timer2_488us();
        #else
            // First half of Manchester bit
            delayMicroseconds(V3_PULSE_LENGHT_US + V3_PULSE_PLUS);
        #endif
                digitalWrite(RF433_TX_PIN, !level);
        #ifdef enable_opt
                // Second half of Manchester bit
                wait_timer2_488us();
        #endif
    }
}

// returns payload for PCR800 precipitation sensor (15 bytes)
uint8_t *payload_pcr800(uint8_t rcode, uint8_t pair_mode, uint8_t battery_low, float pTotal, float pHourly) {
    static uint8_t payload[V3_TX_BYTES];
    uint32_t total;
    uint16_t hourly;
    uint8_t chksum, crc;
        
    // 6 nibbles preamble
    // 1 nibble sync
    // 4 nibbles sensor id
    // 1 nibble V3_CHANNEL 
    // 2 nibbles rolling code
    // 1 nibble flag (battery)
    // n nibbles sensor specific payload (PCR800 n=10, 40 bits)
    // 2 nibbles oregon checksum
    // 2 nibbles crc8 checksum
    memset(payload, 0, V3_TX_BYTES);

    // preamble with 1-bit pulses (6 nibbles) and 1 sync nibble '0101' (28 bits)
    memset(payload, 0xFF, 3); // 1..6
    payload[3] = 0xA0; // 7
  
    // nibbles 8..11: oregon sensor id (16 bits)
    payload[3] |= (sensor_id >> 12) & 0x0F;  // A = bits 15..12
    payload[4] = (sensor_id >> 4) & 0xFF;   // BC = bits 11..4
    payload[5] = (sensor_id & 0x0F) << 4;         // D = bits 3..0
  
    // nibble 12: channel 0..15, PCR800 usually using channel 0 (8 bit)
    payload[5] |= V3_CHANNEL > 15 ? 15 : V3_CHANNEL;
  
    // nibble 13..14 is rolling code, changes on sensor reset (16 bits LSD) 
    payload[6] = rcode;
    
    // nibble 15 Es el encargado de indicar:
        // 0x00 --> Indica Batería OK, sync desabilitado
        // 0x01 --> Indica Batería OK, sync desabilitado, ¿Podría indicar que el phourly esta fuera de rango?
        // 0x40 --> Indica Batería low, sync desabilitado
        // 0x80 --> Indica Batería OK, sync habilitado
        // 0x90 --> Indica Batería OK, sync habilitado, ¿Podría indicar que el phourly esta fuera de rango?
        // 0xC0 --> Indica Batería low, sync habilitado
        // 0xD0 --> Indica Batería low, sync habilitado, ¿Podría indicar que el phourly esta fuera de rango?

    int V3_nibble15 = (pair_mode * 8 + battery_low * 4) * 0x10;
    payload[7] = V3_nibble15;
    
    // nibbles 16..19 rain rate, 20..25 total precipitation
    hourly = pHourly * 100;
    total = pTotal * 1000;
    payload[7] |= ((hourly) % 10);
    payload[8] = ((hourly /10 ) % 10) << 4 | ((hourly / 100) % 10);
    payload[9] = ((hourly / 1000) % 10) << 4 | (total % 10);
    payload[10] = ((total / 10) % 10) << 4 | ((total / 100 ) % 10);
    payload[11] = ((total / 1000) % 10) << 4 | ((total / 10000) % 10);
    payload[12] = ((total / 100000) % 10) << 4;

    // checksum (8 bits) for nibbles 16..25 with sensor specific data (sum of nibbles)
    chksum = oregon_checksum_v3(payload, V3_PAYLOAD_NIBBLES);
    payload[12] |= (chksum & 0xf0) >> 4;
    payload[13] = (chksum & 0x0f) << 4;
    
    // crc8 checksum for V3 protocol (8 bits)
    crc = crc8_checksum_v3(payload, V3_PAYLOAD_NIBBLES);
    payload[13] |= (crc & 0xf0) >> 4;
    payload[14] = (crc & 0x0f) << 4;
 
    return payload;  
}


// send manchester encoded payload for a Oregon V3 sensor
void send_data_v3(uint8_t *payload, uint8_t len) {
    uint8_t i;
    #ifdef REGUISTRO_SERIAL
      #ifdef DEBUG_PAYLOAD
          Serial.print(millis());
          Serial.print(": V3 Payload [ ");
          for (i = 0; i < len; i++) {
              if (payload[i] < 16)
                  Serial.print("0");
              Serial.print(payload[i], HEX);
              Serial.print(" ");
          }
          Serial.println("]");
      #endif
    #endif
    digitalWrite(RF433_TX_PIN, LOW);
    #ifdef enable_opt
        wait_timer2_488us();
    #else
        txMicros = micros();
    #endif
    for (i = 0; i < len; i++)
        manchester_encode_v3(payload[i]);

    // need to add extra delay after last low to high 
    // pulse since there is no more data to come...
    if ((payload[len - 1] & 0x08) == 0) //Testeando
        #ifdef enable_opt
            wait_timer2_488us();
        #else
            delayMicroseconds(V3_PULSE_LENGHT_US);
        #endif
    digitalWrite(RF433_TX_PIN, LOW);
}

// ---------------------------------
// Función de medición de la batería
// ---------------------------------
//Mide el voltaje de la batería y indica batería baja en caso de que este por debajo de lo establecido
// Devuelve el VCC en voltios (p. ej. 3.29).
float readVcc() {
  // Referencia = VCC, entrada = bandgap interno de 1.1 V
  ADMUX = _BV(REFS0) | _BV(MUX3) | _BV(MUX2) | _BV(MUX1);
  ADCSRA |= _BV(ADEN);          // por si el ADC sigue apagado tras la suspensión
  delay(2);                     // estabiliza el bandgap

  // Descarta la primera conversión tras cambiar de referencia
  ADCSRA |= _BV(ADSC);
  while (bit_is_set(ADCSRA, ADSC));

  ADCSRA |= _BV(ADSC);
  while (bit_is_set(ADCSRA, ADSC));
  uint16_t raw = ADC;
  if (raw == 0) return 0;       // evita dividir entre 0

  float mv = 1125300.0f / raw;  // 1.1 V * 1023 * 1000
  return (mv / 1000.0f);
}

// --------------------------------------------------------
// Función para la limitación de valores de temperatura y humedad (Evita valores fuera de rango del protocolo Oregon V3)
// --------------------------------------------------------
void oregon_v3_clamp(float &p_total, float &p_hourly){
    #ifdef ENABLE_OREGON_V3_CLAMP
        if (p_total < 0.0f)
            p_total = 0.0f;
        else if (p_total > 999.999f)
            p_total = 999.999f;

        if (p_hourly < 0.0f)
            p_hourly = 0.0f;
        else if (p_hourly > 99.99f)
            p_hourly = 99.99f;
    #endif
}

// ------------------------------------------------
// Funciones de optimización de consumo de energía con el oscilador de 32Khz
// ------------------------------------------------
#ifdef enable_opt

    // Obtiene el prescaler/OCR2A más apropiados
    // para el tiempo solicitado, expresado en ciclos
    // de 32.768 kHz.
    Timer2Window Timer2_GetBestWindow(uint32_t cycles)
    {
        static const uint16_t prescaler[7] = {
            1, 8, 32, 64, 128, 256, 1024
        };

        static const uint8_t bits[7] = {
            (1 << CS20),
            (1 << CS21),
            (1 << CS21) | (1 << CS20),
            (1 << CS22),
            (1 << CS22) | (1 << CS20),
            (1 << CS22) | (1 << CS21),
            (1 << CS22) | (1 << CS21) | (1 << CS20)
        };

        Timer2Window best = { 0, 0, 0 };

        /* Máximo que puede generar Timer2:
        256 ticks × 1024 = 262144 ciclos */
        if (cycles >= 262144UL)
        {
            best.prescaler_bits =
                (1 << CS22) | (1 << CS21) | (1 << CS20);

            best.ocr2a = 255;
            best.nominal_cycles = 262144UL;

            return best;
        }

        uint32_t best_error = UINT32_MAX;

        for (uint8_t i = 0; i < 7; i++)
        {
            /*
            * Número de ticks Timer2 necesarios.
            * Redondeo al entero más próximo.
            */
            uint32_t ticks =
                (cycles + prescaler[i] / 2) / prescaler[i];

            /* Timer2 permite 1..256 ticks */
            if (ticks == 0)
                ticks = 1;

            if (ticks > 256)
                ticks = 256;

            uint32_t nominal_cycles =
                ticks * prescaler[i];

            uint32_t error =
                (nominal_cycles > cycles)
                ? (nominal_cycles - cycles)
                : (cycles - nominal_cycles);

            if (error < best_error)
            {
                best_error = error;

                best.prescaler_bits = bits[i];
                best.ocr2a = (uint8_t)(ticks - 1);
                best.nominal_cycles = nominal_cycles;
            }
        }

        return best;
    }

    //Establece el prescaler y el ocr2a
    void Timer2_SetWindow(uint8_t prescaler_bits, uint8_t ocr2a_put, uint8_t &last_prescaler_bits, uint8_t &last_ocr2a)
    {

        /* Reiniciar contador si cambia la configuración */
        if ((prescaler_bits != last_prescaler_bits) ||
            (ocr2a_put != last_ocr2a))
        {
            TCNT2 = 0;

            while (ASSR & (1 << TCN2UB));
        }

        /* Cambiar OCR2A solamente si ha cambiado */
        if (ocr2a_put != last_ocr2a)
        {
            OCR2A = ocr2a_put;

            while (ASSR & (1 << OCR2AUB));
        }

        /* Cambiar prescaler solamente si ha cambiado */
        if (prescaler_bits != last_prescaler_bits)
        {
            TCCR2B = prescaler_bits;

            while (ASSR & (1 << TCR2BUB));
        }

        /* Guardar configuración actual para la próxima llamada */
        last_prescaler_bits = prescaler_bits;
        last_ocr2a = ocr2a_put;
    }

    //Establece el prescaler/ocr2a para emitir una interupción cada 488us
    void set_emision_period_488us(){
        uint8_t prescaler_put = (1 << CS21);
        uint8_t ocr2a_put = 1;
        Timer2_SetWindow(prescaler_put, ocr2a_put, last_prescaler_bits, last_ocr2a);
    }

    // Rutina de Servicio de Interrupción (ISR)
    ISR(TIMER2_COMPA_vect) { 
        if (started_transmision){
            trans_time ++;
        }
        timer2_tick = 1; 
    }
#endif

// ---------------------------------------
// Configuración inicial
// ---------------------------------------
void setup() {
    //Config preliminar
    pinMode(RF433_TX_PIN, OUTPUT);
    pinMode(RF433_VCC, OUTPUT);
    pinMode(LED_PIN, OUTPUT);

    #ifdef REGUISTRO_SERIAL
      Serial.begin(38400);
    #endif

    #ifdef enable_opt
        //Configuración inicial del oscilador/timer2
        cli();
        TIMSK2 = 0; TCCR2A = 0; TCCR2B = 0;
        ASSR |= (1 << AS2);
        TCNT2 = 0; OCR2A = 1;
        TCCR2A = (1 << WGM21);                       // CTC
        while (ASSR & ((1<<TCN2UB)|(1<<OCR2AUB)|(1<<TCR2AUB)|(1<<TCR2BUB)));
        TIFR2  = (1<<OCF2A)|(1<<OCF2B)|(1<<TOV2);
        TIMSK2 = (1 << OCIE2A);                      // compare match, no overflow
        sei();
    #endif

    //Configuración general
    //Tipo de programa
    switch (mod_program){
        case 0: // Emulacion 100% original al sensor (modo emparejamiento durante 30m tras el inicio del programa y rolling code varía en cada reset/apagado)
            randomSeed(analogRead(A0) ^ micros()); // random seed for rolling code
            rcode = random(0x01, 0xFE);
            type_pairmode = 1;
            break;
        case 1: // Emulacion con modo emparejamiento (durante 30m tras el inicio del programa) y rolling code fijo
            type_pairmode = 1;
            break;
        case 2: // Emulacion con modo emparejamiento siempre activo y rolling code fijo (Identificador unico)
            type_pairmode = 2;
            break;
        case 3: // Emulacion con modo emparejamiento desactivado y rolling code fijo
            type_pairmode = 0;
            break;
        case 4: // Emulacion con modo emparejamiento desactivado y rolling code variable (No se para que se usaría)
            randomSeed(analogRead(A0) ^ micros()); // random seed for rolling code
            rcode = random(0x01, 0xFE);
            type_pairmode = 0;
            break;
        default: // Error, establece mod_program un valor correcto
            error = 1;
            break;
    }

    #ifdef enable_opt
        //Convierte los segundos de emisión a ciclos del oscilador de 32Khz
        V3_TX_INTERVAL_CYCLES = (uint32_t)V3_TX_INTERVAL_SECS * 32768UL;
    #else
        V3_TX_INTERVAL_MSECS = (uint32_t)(V3_TX_INTERVAL_SECS * 1000.0f);
    #endif

    #ifdef REGUISTRO_SERIAL
        Serial.print(F("\n\nStarting Oregon V3 PCR800 emulator...\n\n"));
        if (error == 1){
            Serial.println("ERROR, establece la variable mod_program bien");
            Serial.print("Parando el programa ...");
        } else {
            Serial.print("Modo de programa seleccionado: ");
            Serial.print(mod_program);
            Serial.print(", Rolling code: ");
            Serial.print(rcode, HEX);
            Serial.print(", Channel: ");
            Serial.print(V3_CHANNEL);
            Serial.print(", Transmission interval: ");
            Serial.print(V3_TX_INTERVAL_SECS);
            Serial.print(", RF433 packets: ");
            Serial.println(V3_TX_BYTES);
        }
    #endif

    if (error == 1){
        while (1) {
                digitalWrite(LED_PIN, HIGH);
                delay(250);
                digitalWrite(LED_PIN, LOW);
                delay(250);
            }
    }
}

void loop() {
    #ifdef enable_opt
    if (temp_transmi_cycles > window.nominal_cycles){
        temp_transmi_cycles = temp_transmi_cycles - window.nominal_cycles;
    } else {
        temp_transmi_cycles = 0;
    }

    // Configuración de envío del mensaje
    if (temp_transmi_cycles == 0){
        //Variables de emisión
            //Tiempo hasta la siguiente emisión
            temp_transmi_cycles = V3_TX_INTERVAL_CYCLES;
            //Pone a 0 el número de pulsos de 488us
            trans_time = 0;
            trans_cycles = 0; //Conversión a ciclos de pulsos
            //Indica que se ha iniciado la transmisión
            started_transmision = 1;
            //Aumenta el contador de total_time
            total_time += (uint64_t)V3_TX_INTERVAL_CYCLES * 1000ULL / 32768ULL;
        //Establece la configuración del timer2 para la emisión
        set_emision_period_488us();
    #else
    uint32_t now = millis();
    if (first_tx || (uint32_t)(now - last_millis_trans) >= V3_TX_INTERVAL_MSECS) {
        first_tx = false;
        last_millis_trans = now;
    #endif

        //Encargado de contar los 30m para el sync_mode "emparejamiento"
        switch (type_pairmode){
            case 0:
                pair_mode = 0;
                break;
            case 1:
                if (disable_sync_check == 0) {
                    #ifdef enable_opt
                    if (total_time < time_stop_sync) {
                    #else
                    if (millis() < time_stop_sync){
                    #endif
                        pair_mode = 1;
                    } else {
                        pair_mode = 0;
                        disable_sync_check = 1;
                    }
                }
                break;
            case 2:
                pair_mode = 1;
                break;
        }

        //Comprueba el voltaje de la batería
        if (check_voltaje_batery){
            battery_voltaje = readVcc() + vol_calibrate;
            if (battery_voltaje > vol_low){
                battery_status = 0;
            } else {
                battery_status = 1;
            }
        }

        //En caso de modificar el programa para añadir una funcionalidad real, este es buen lugar para llamar al sensor y que obtenga los datos. Aquí tambien se debe de implementar el cambio de p_total cuando es mayor a 999.999, para que pase a 0 y siga contando. (No he comprobado si el sensor original hace esto, pero es lo más lógico)

        //Limita los valores de p_total y p_hourly para que no se salgan del rango del protocolo Oregon V3
        #ifdef ENABLE_OREGON_V3_CLAMP
            oregon_v3_clamp(p_total, p_hourly);
        #endif

        //Enciende el led de referencia
        digitalWrite(LED_PIN, HIGH);
        delay(20);
        digitalWrite(LED_PIN, LOW);
        //Alimenta el RF433
        digitalWrite(RF433_VCC, HIGH);
        //Crea y envia el mensaje
        send_data_v3(payload_pcr800(rcode, pair_mode, battery_status, p_total, p_hourly), V3_TX_BYTES);
        digitalWrite(RF433_VCC, LOW);

        #ifdef REGUISTRO_SERIAL
            Serial.print("PCR800 Data transmitted: ");
            Serial.print("Sync mode: ");
            if (pair_mode == 1){
              Serial.print("Enabled");
            } else {
              Serial.print("Disable");
            };
            Serial.print(", Battery status: ");
            if (battery_status == 0){
                Serial.print("Ok");
            }else if (battery_status == 1){
                Serial.print("Low");
            }
            Serial.print(", (Precipitation Total: ");
            Serial.print(p_total, 3);
            Serial.print(" inches, Hourly: ");
            Serial.print(p_hourly, 2);
            Serial.print(", inches");
            Serial.println(")");
            Serial.println();
        #endif
        #ifdef DEBUG_INC
            // increase readings for testing
            p_hourly += 0.01;
            if (p_hourly > 3.0)
                p_hourly = 0.5;
            p_total += 0.004;
            if (p_total > 20)
                p_total = 10;
        #endif
    #ifdef enable_opt
        // Obtiene el tiempo que ha tardado en enviar el mensaje
        //Para el contador de ciclos durante la emisión
        started_transmision = 0;
        // trans_time = número de pulsos de 488,28125 us.
        trans_cycles = trans_time * 16UL;
        //Se calcula el tiempo restante para la siguiente emisión
        temp_transmi_cycles = temp_transmi_cycles - trans_cycles;
        //Se obtiene la siguiente ventana del periodo de suspensión
        window = Timer2_GetBestWindow(temp_transmi_cycles);
        //Se establece los parámetros para el timer2
        Timer2_SetWindow(window.prescaler_bits, window.ocr2a, last_prescaler_bits, last_ocr2a);
        //Si el tiempo que debe estar suspendido es menor a x
        if (window.nominal_cycles < min_cycles_sleep){
            //Espera a que pase el pulso
            timer2_tick = 0;
            while (!timer2_tick) {}
            now_sleep = 0;
        } else {
            now_sleep = 1;
        }
    } else {
        //Obtiene el siguiente periodo de suspensión
        window = Timer2_GetBestWindow(temp_transmi_cycles);
        Timer2_SetWindow(window.prescaler_bits, window.ocr2a, last_prescaler_bits, last_ocr2a);
        //Si el tiempo que debe estar suspendido es menor a x
        if (window.nominal_cycles < min_cycles_sleep){
            //Espera a que pase el pulso
            timer2_tick = 0;
            while (!timer2_tick) {}
            now_sleep = 0;
        } else {
            now_sleep = 1;
        }
    #endif
    }
    #ifdef enable_opt
        if (now_sleep){
            #ifdef REGUISTRO_SERIAL
                Serial.flush();
            #endif
            //Configuración de optimización
            LowPower.powerSave(SLEEP_FOREVER, ADC_OFF, BOD_OFF, TIMER2_ON);
        }
    #endif
}
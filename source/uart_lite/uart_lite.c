/*
 * my_uart.c
 *
 *  Created on: 12 jun. 2026
 *      Author: Ignacio Mehle
 */

#include <uart_lite/uart_lite.h>
#include "LPC845.h"
#include "fsl_usart.h"

// UART INSTANCES
static USART_Type* uart[] = {
	USART0,
	USART1,
	USART2};
static IRQn_Type uart_irqn[]  = {
	USART0_IRQn, 
	USART1_IRQn, 
	USART2_IRQn};

// VARIABLES DE LA LIBRERIA
volatile ring_buffer_t rx_buffer[UART_INSTANCES];
volatile ring_buffer_t tx_buffer[UART_INSTANCES];
volatile uart_stats_t uart_stats[UART_INSTANCES];
static uart_mode_t uart_mode[UART_INSTANCES] = {0};
static volatile uint8_t lines_in[UART_INSTANCES] = {0};
static volatile uint8_t lines_out[UART_INSTANCES] = {0};

// RING BUFFERS
static bool buffer_push(volatile ring_buffer_t *rb, uint8_t byte);
static bool buffer_pop(volatile ring_buffer_t *rb, uint8_t *pbyte);
static bool buffer_unpush(volatile ring_buffer_t *rb);
static size_t buffer_free(volatile ring_buffer_t *rb);
static inline uint32_t uart_critical_enter(uint8_t n);
static inline void uart_critical_exit(uint8_t n, uint32_t estado);

// TERMINAL
static void rx_terminal(uint8_t n, uint8_t c);

// ISR UART
void uart_irq_handler(uint8_t n)
{
	uint32_t flags = USART_GetStatusFlags(uart[n]);
	
	// Errores: se cuentan y limpian haya o no dato listo
	uint32_t err = flags & (kUSART_HardwareOverrunFlag | kUSART_FramErrorFlag |
	                        kUSART_ParityErrorFlag | kUSART_RxNoiseFlag);
	if (err) {
		if (err & kUSART_HardwareOverrunFlag) uart_stats[n].overrun++;
		if (err & kUSART_FramErrorFlag)       uart_stats[n].framing++;
		if (err & kUSART_ParityErrorFlag)     uart_stats[n].parity++;
		if (err & kUSART_RxNoiseFlag)         uart_stats[n].noise++;
		USART_ClearStatusFlags(uart[n], err); // W1C via SDK
	}

	// RX
	if (flags & kUSART_RxReady) {
		// Leo byte recibido (libera RXRDY)
		uint8_t c = USART_ReadByte(uart[n]);
		
		// Un overrun no corrompe el byte leido; los otros errores si
		if (err & ~(uint32_t)kUSART_HardwareOverrunFlag) {
			// descartar byte corrupto
		}
		else {
			uart_stats[n].rx++;

			// Dependiendo del modo, proceso el caracter o no
			if (uart_mode[n] == UART_MODE_TERMINAL) rx_terminal(n, c);
			else if (!buffer_push(&rx_buffer[n], c)) uart_stats[n].rx_drop++;
		}
	}

	// TX
	if (flags & kUSART_TxReady) {
		uint8_t out = 0;
		// Si hay dato lo envio (incluido 0x00)
		if (buffer_pop(&tx_buffer[n], &out)) USART_WriteByte(uart[n], out);
		// Si no hay mas caracteres en el buffer apago la IRQ
		else USART_DisableInterrupts(uart[n], kUSART_TxReadyInterruptEnable);
	}
}

static void rx_terminal(uint8_t n, uint8_t c)
{
	// true si el ultimo byte fue CR (una por instancia)
	static bool last_was_cr[UART_INSTANCES];

	// --- CR / LF / CRLF ---
	// Es el LF de un par CRLF: la linea ya se cerro con el CR
	bool lf_de_crlf = (c == '\n') && last_was_cr[n];
	// Se actualiza con cada byte: true solo si este es un CR
	last_was_cr[n] = (c == '\r');
	if (lf_de_crlf) return;

	// --- FIN DE LINEA ---
	if (c == '\r' || c == '\n') {
		// Cuento lineas en vez de usar un flag: si llegan dos
		// antes de que el main atienda, no se pierde ninguna.
		// Solo cuento si el '\0' realmente entro.
		if (buffer_push(&rx_buffer[n], '\0')) lines_in[n]++;
		// Puede fallar si hay muchas lineas sin leer
		else uart_stats[n].rx_drop++;
	}
	// --- BACKSPACE (0x08 BS o 0x7F DEL, segun la terminal) ---
	else if (c == '\b' || c == 0x7F) {
		// Eco solo si habia algo para borrar en la linea actual.
		// "\b \b": retrocede, tapa con un espacio y retrocede
		if (buffer_unpush(&rx_buffer[n]) && ECHO_ENABLED) uart_write(n, "\b \b");
	}
	// --- CARACTER COMUN ---
	// Ignoro 0x00: cortaria el string antes de tiempo
	else if (c != '\0') {
		// Exijo mas de 1 lugar libre: el ultimo queda para el '\0',
		// asi un Enter puede cerrar una linea que lleno el buffer
		if (buffer_free(&rx_buffer[n]) > 1) {
			buffer_push(&rx_buffer[n], c);
			// Eco solo de lo que se guardo
			if (ECHO_ENABLED) uart_putc(n, c);
		}
		else uart_stats[n].rx_drop++;
	}
}

void uart_init(uint8_t n, uint32_t baudrate, uart_mode_t mode)
{
	uart_mode[n] = mode;
	usart_config_t config;
	USART_GetDefaultConfig(&config);

	// Parametros de la UART0
	config.baudRate_Bps  = baudrate;
	config.parityMode    = kUSART_ParityDisabled;   // o kUSART_ParityEven/Odd
	config.stopBitCount  = kUSART_OneStopBit;       // o kUSART_TwoStopBit
	config.bitCountPerChar = kUSART_8BitsPerChar;
	config.enableTx      = true;
	config.enableRx      = true;
	// Init uart
	// Ver de modificar la funcion para validar
	if (USART_Init(uart[n], &config, CLOCK_GetFreq(kCLOCK_MainClk)) != kStatus_Success) return;

	// Habilito IRQ de RX
	uart_enable_irq(n);
}

void uart_enable_irq(uint8_t n)
{
	// Habilito IRQ de RX
	USART_EnableInterrupts(uart[n], kUSART_RxReadyInterruptEnable);// |
									//kUSART_HardwareOverRunInterruptEnable);
    NVIC_EnableIRQ(uart_irqn[n]);
}

bool uart_read_byte(uint8_t n, uint8_t *pb)
{ 
	return buffer_pop(&rx_buffer[n], pb);
}

char uart_getc(uint8_t n)
{
	uint8_t c = 0;
	if(buffer_pop(&rx_buffer[n], &c)) return (char) c;
	else return '\0';
}

uint8_t uart_eol_received(uint8_t n)
{
	if (lines_in[n] == lines_out[n]) return 0;
	lines_out[n]++;      // llamar a readline una vez por cada 1
	return 1;
}

size_t uart_readline(uint8_t n, char *line)
{
	// contador
	int i = 0;
	// lectura inicial
	char c = uart_getc(n);
	while (c) {
		// copio byte
		line[i] = c;
		// incremento
		//line++;
		i++;
		// vuelvo a leer
		c = uart_getc(n);
	}
	// aseguro terminacion de string
	line[i] = '\0';
	// devuelvo caracteres no nulos leidos de buffer
	return (size_t) i;
}

bool uart_putc(uint8_t n, uint8_t c)
{
	uint32_t estado = uart_critical_enter(n); // SECCION CRITICA
	bool ok = buffer_push(&tx_buffer[n], c);
	uart_critical_exit(n, estado); // END SECCION CRITICA

	if (!ok) uart_stats[n].tx_drop++;
	USART_EnableInterrupts(uart[n], kUSART_TxReadyInterruptEnable);
	return ok;
}

size_t uart_write_blocking(uint8_t n, const char *ptr)
{
	size_t bytes = 0; // bytes escritos
	while (*ptr != 0) {
		// Espera TXRDY y escribe - sin gap entre bytes
		while (!(USART_GetStatusFlags(uart[n]) & kUSART_TxReady));
		USART_WriteByte(uart[n], *ptr);
		// Muevo puntero
		ptr++;
		// Incremento contador de bytes escritos
		bytes++;
	}
	// TXIDLE una sola vez al final: garantiza que el último byte
	// salió completo antes de que la función retorne
	while (!(USART_GetStatusFlags(uart[n]) & kUSART_TxIdleFlag));
	return bytes;
}

size_t uart_write(uint8_t n, const char *line)
{
	size_t bytes = 0; // bytes escritos
	// validar el push antes de incrementar contador y puntero
	while (line[bytes] && uart_putc(n,(uint8_t)line[bytes])) bytes++;
	// while (line[bytes] && buffer_push(&tx_buffer[n], (uint8_t)line[bytes])) bytes++;
	// habilito TX IRQ (si solo uso buffer_push())
	// USART_EnableInterrupts(uart[n], kUSART_TxReadyInterruptEnable);
	return bytes;
}

static bool buffer_push(volatile ring_buffer_t *rb, uint8_t byte)
{
	// calculo la posicion del nuevo head
	uint8_t next_head = (rb->head + 1) & RING_BF_MASK;
	// uint8_t next_head = (rb->head + 1) % UART_BUFFER_SIZE;
	// si next apunta a tail, el buffer esta lleno
	if (next_head == rb->tail) {
		// overflow, retorno false
		return false;
	}
	// copio caracter
	rb->bf[rb->head] = byte;
	// actualizo head
	rb->head = next_head;
	return true;
}

static bool buffer_pop(volatile ring_buffer_t *rb, uint8_t *pbyte)
{
	// si la queue esta vacia retorno false (previamente \0)
	if (rb->tail == rb->head) return false;
	// leo caracter y devuelvo
	*pbyte = rb->bf[rb->tail];
	// calculo nueva posicion de tail
	rb->tail = (rb->tail + 1) & RING_BF_MASK;
	//rb->tail = (rb->tail + 1) % UART_BUFFER_SIZE;
	return true;
}

static bool buffer_unpush(volatile ring_buffer_t *rb)
{
    if (rb->head == rb->tail) return false;  // nada que borrar
	uint8_t prev = (rb->head - 1) & RING_BF_MASK;
	if (rb->bf[prev] == '\0') return false;  // no cruzo a la linea anterior
	rb->head = prev;
    // rb->head = (rb->head - 1) & RING_BF_MASK;
    // rb->head = (rb->head - 1) % UART_BUFFER_SIZE;
    return true;
}

static size_t buffer_free(volatile ring_buffer_t *rb)
{
	return (rb->tail - rb->head - 1) & RING_BF_MASK;
}

size_t uart_tx_free(uint8_t n)
{ 
	return buffer_free(&tx_buffer[n]);
}

static inline uint32_t uart_critical_enter(uint8_t n)
{
	uint32_t estaba = NVIC_GetEnableIRQ(uart_irqn[n]);
	NVIC_DisableIRQ(uart_irqn[n]);
	return estaba;
}

static inline void uart_critical_exit(uint8_t n, uint32_t estaba)
{
	if (estaba) NVIC_EnableIRQ(uart_irqn[n]);
}

#if ISR_ON_MAIN == 0
void USART0_IRQHandler(void)
{
	uart_irq_handler(0);
	SDK_ISR_EXIT_BARRIER;
}
void USART1_IRQHandler(void)
{
	uart_irq_handler(1);
	SDK_ISR_EXIT_BARRIER;
}
void USART2_IRQHandler(void)
{
	uart_irq_handler(2);
	SDK_ISR_EXIT_BARRIER;
}
#endif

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
volatile uint8_t flag_new_line[UART_INSTANCES] = {0};
static uart_mode_t mode[UART_INSTANCES];

volatile uart_stats_t uart_stats[UART_INSTANCES];
static volatile uint8_t lines_in[UART_INSTANCES], lines_out[UART_INSTANCES];
// volatile uint8_t write_lock = 0;

// RING BUFFERS
static bool buffer_push(volatile ring_buffer_t *rb, char c);
static bool buffer_pop(volatile ring_buffer_t *rb, char *c);
static uint8_t buffer_unpush(volatile ring_buffer_t *rb);
static size_t buffer_free(volatile ring_buffer_t *rb);
static void rx_terminal(uint8_t n, char c);

// ISR UART
void uart_irq_handler(uint8_t n)
{
	uint32_t flags = USART_GetStatusFlags(uart[n]);
	static uint8_t last_was_cr[UART_INSTANCES] = {0};
	char rx_echo[4] = {0};
	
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
			
			// Si llego caracter CR
			if (c == '\r') {
				last_was_cr[n] = 1;
				// termino el string
				buffer_push(&rx_buffer[n], '\0');
				// levanto flag de nueva linea
				flag_new_line[n] = 1;

			}
			// Si llego caracter LF
			else if (c == '\n') {
				// Si previamente llego un CR, es un CRLF
				// Ignoro el LF
				if (last_was_cr[n]) last_was_cr[n] = 0;
				else {
					// Es un LF solo
					buffer_push(&rx_buffer[n], '\0');
					// levanto flag de nueva linea
					flag_new_line[n] = 1;
				}
			}
			// Si llego backspace
			// Teraterm manda 0x08 (ASCII BS).
			// Algunos terminales mandan 0x7F (DEL).
			// Conviene manejar los dos:
			else if (c == '\b' || c == 0x7F) {
				if (buffer_unpush(&rx_buffer[n])) {
					// habia algo: mandar secuencia de borrado
					rx_echo[0] = '\b';
					rx_echo[1] = ' ';
					rx_echo[2] = '\b';
					rx_echo[3] = '\0';
#if ECHO_ENABLED
					uart_write(n, rx_echo);
#endif
				}
				else {
					// buffer vacio: no echo
					rx_echo[0] = '\0';
				}
				last_was_cr[n] = 0;
			}
			else {
				last_was_cr[n] = 0;
				buffer_push(&rx_buffer[n], c);
				// escribo echo de caracter
				rx_echo[0] = c;
				rx_echo[1] = '\0';

#if ECHO_ENABLED
				uart_write(n, rx_echo);
#endif
			}
		}
	}

	// TX
	if (flags & kUSART_TxReady) {
		char out = 0;
		// Si hay dato lo envio (incluido 0x00)
		if (buffer_pop(&tx_buffer[n], &out)) USART_WriteByte(uart[n], (uint8_t)out);
		// Si no hay mas caracteres en el buffer apago la IRQ
		else USART_DisableInterrupts(uart[n], kUSART_TxReadyInterruptEnable);
	}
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

void uart_init(uint8_t n, uint32_t baudrate, uart_mode_t m)
{
	mode[n] = m;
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

bool uart_read_byte(uint8_t n, uint8_t *c) 
{ 
	return buffer_pop(&rx_buffer[n], (char *)c); 
}

char uart_getc(uint8_t n)
{
	char c = 0;
	buffer_pop(&rx_buffer[n], &c);
	return c;
}

uint8_t inline uart_eol_received(uint8_t n)
{
	if (flag_new_line[n]) {
		flag_new_line[n] = 0;
		return 1;
	}
	else return 0;
}

size_t uart_readline(uint8_t n, char *ptr)
{
	// contador
	int i = 0;
	// lectura inicial
	char c = uart_getc(n);
	while (c) {
		// copio byte
		ptr[i] = c;
		// incremento
		ptr++;
		i++;
		// vuelvo a leer
		c = uart_getc(n);
	}
	// aseguro terminacion de string
	ptr[i] = '\0';
	// devuelvo caracteres no nulos leidos de buffer
	return (size_t) i;
}

bool uart_putc(uint8_t n, char c)
{
	// uint32_t primask = DisableGlobalIRQ();      // seccion critica
	bool ok = buffer_push(&tx_buffer[n], c);
	// EnableGlobalIRQ(primask);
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

size_t uart_write(uint8_t n, const char *ptr)
{
	size_t bytes = 0; // bytes escritos
	while (*ptr != 0) {
		// validar el push antes de incrementar contador y puntero
		// if (uart_putc(n, ptr[bytes]))
		if (buffer_push(&tx_buffer[n], *ptr)){
			// Muevo puntero
			ptr++;
			// Incremento contador de bytes escritos
			bytes++;
		}
		else break;
	}
	// habilito TX IRQ
	USART_EnableInterrupts(uart[n], kUSART_TxReadyInterruptEnable);
	return bytes;
}

static bool buffer_push(volatile ring_buffer_t *rb, char c)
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
	rb->bf[rb->head] = c;
	// actualizo head
	rb->head = next_head;
	return true;
}

static bool buffer_pop(volatile ring_buffer_t *rb, char *c)
{
	// si la queue esta vacia retorno false (previamente \0)
	if (rb->tail == rb->head) return false;
	// leo caracter y devuelvo
	*c = rb->bf[rb->tail];
	// calculo nueva posicion de tail
	rb->tail = (rb->tail + 1) & RING_BF_MASK;
	//rb->tail = (rb->tail + 1) % UART_BUFFER_SIZE;
	return true;
}

// Retorna 1 si había algo para borrar, 0 si el buffer estaba vacío
static uint8_t buffer_unpush(volatile ring_buffer_t *rb)
{
    if (rb->head == rb->tail) return 0;  // nada que borrar
	uint8_t prev = (rb->head - 1) & RING_BF_MASK;
	if (rb->bf[prev] == '\0') return 0;  // no cruzo a la linea anterior
	rb->head = prev;
    // rb->head = (rb->head - 1) & RING_BF_MASK;
    // rb->head = (rb->head - 1) % UART_BUFFER_SIZE;
    return 1;
}

static size_t buffer_free(volatile ring_buffer_t *rb)
{
	return (rb->tail - rb->head - 1) & RING_BF_MASK;
}

// En la ISR, el byte valido queda asi:
//     uart_stats[n].rx++;
//     if (mode[n] == UART_MODE_TERMINAL) rx_terminal(n, c);
//     else if (!buffer_push(&rx_buffer[n], c)) uart_stats[n].rx_drop++;
static void rx_terminal(uint8_t n, char c)
{
	static bool last_was_cr[UART_INSTANCES];
	bool lf_de_crlf = (c == '\n') && last_was_cr[n];
	last_was_cr[n] = (c == '\r');
	if (lf_de_crlf) return;

	if (c == '\r' || c == '\n') {
		if (buffer_push(&rx_buffer[n], '\0')) lines_in[n]++;
		else uart_stats[n].rx_drop++;
	}
	else if (c == '\b' || c == 0x7F) {
		if (buffer_unpush(&rx_buffer[n]) && ECHO_ENABLED) uart_write(n, "\b \b");
	}
	else if (c != '\0') {
		if (buffer_free(&rx_buffer[n]) > 1) {   // reservo lugar para el '\0'
			buffer_push(&rx_buffer[n], c);
			if (ECHO_ENABLED) uart_putc(n, c);
		}
		else uart_stats[n].rx_drop++;
	}
}

size_t uart_tx_free(uint8_t n)
{ 
	return buffer_free(&tx_buffer[n]);
}
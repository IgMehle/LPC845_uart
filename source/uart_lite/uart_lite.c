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

// RING BUFFERS
static void buffer_push(volatile ring_buffer_t *rb, char c);
static char buffer_pop(volatile ring_buffer_t *rb);
static uint8_t buffer_unpush(volatile ring_buffer_t *rb);

// ISR UART
void uart_irq_handler(uint8_t n)
{
	uint32_t flags = USART_GetStatusFlags(uart[n]);
	static uint8_t last_was_cr[UART_INSTANCES] = {0};
	static char rx_echo[4] = {0};
	static char c = 0;

	// RX
	if (flags & kUSART_RxReady) {
		// Revisar errores ANTES de leer el dato
		uint32_t err = flags & (kUSART_FramErrorFlag |
		                        kUSART_ParityErrorFlag |
		                        kUSART_RxNoiseFlag);
		if (err) {
			USART_ClearStatusFlags(uart[n], err); // W1C vía SDK
			(void)USART_ReadByte(uart[n]);        // descartar byte corrupto
		}
		else {
			// Leo byte recibido
			uint8_t c = USART_ReadByte(uart[n]);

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
		// Hay caracter no nulo en el buffer?
		c = buffer_pop(&tx_buffer[n]);
		// Si es valido lo envio
		if (c) USART_WriteByte(uart[n], c);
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

void uart_init(uint8_t n, uint32_t baudrate)
{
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

uint8_t inline uart_eol_received(uint8_t n)
{
	if (flag_new_line[n]) {
		flag_new_line[n] = 0;
		return 1;
	}
	else return 0;
}

char uart_getc(uint8_t n)
{
	return buffer_pop(&rx_buffer[n]);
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
	// devuelvo bytes leidos de buffer
	return (size_t) i;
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
		// revisar si se puede validar el push antes de incrementar contador y puntero
		buffer_push(&tx_buffer[n], *ptr);
		// Muevo puntero
		ptr++;
		// Incremento contador de bytes escritos
		bytes++;
	}
	// habilito TX IRQ
	USART_EnableInterrupts(uart[n], kUSART_TxReadyInterruptEnable);
	return bytes;
}

static void buffer_push(volatile ring_buffer_t *rb, char c)
{
	// calculo la posicion del nuevo head
	uint8_t next_head = (rb->head + 1) & RING_BF_MASK;
	// uint8_t next_head = (rb->head + 1) % UART_BUFFER_SIZE;
	// si next apunta a tail, el buffer esta lleno
	if (next_head == rb->tail) {
		// overflow
		return;
	}
	// copio caracter
	rb->bf[rb->head] = c;
	// actualizo head
	rb->head = next_head;
	return;
}

static char buffer_pop(volatile ring_buffer_t *rb)
{
	// si la queue esta vacia retorno caracter nulo
	if (rb->tail == rb->head) return '\0';
	// leo caracter
	char c = rb->bf[rb->tail];
	// calculo nueva posicion de tail
	rb->tail = (rb->tail + 1) & RING_BF_MASK;
	//rb->tail = (rb->tail + 1) % UART_BUFFER_SIZE;
	// retorno caracter leido
	return c;
}

// Retorna 1 si había algo para borrar, 0 si el buffer estaba vacío
static uint8_t buffer_unpush(volatile ring_buffer_t *rb)
{
    if (rb->head == rb->tail) return 0;  // nada que borrar
    rb->head = (rb->head - 1) & RING_BF_MASK;
    // rb->head = (rb->head - 1) % UART_BUFFER_SIZE;
    return 1;
}

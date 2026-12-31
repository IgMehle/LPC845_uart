/*
 * my_uart.h
 *
 *  Created on: 12 jun. 2026
 *      Author: Ignacio Mehle
 */

#ifndef UART_LITE_H_
#define UART_LITE_H_

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

// BUFFER SIZE
#define UART_BUFFER_SIZE	128
#define RING_BF_MASK		(UART_BUFFER_SIZE - 1)

// UART N INSTANCES
#ifndef UART_INSTANCES
#define UART_INSTANCES 2
#endif

// UART HANDLE
//typedef uint8_t	uart_handle_t;

// CONFIGS
#define ECHO_ENABLED 1
#define STATS_ENABLED 1

// MODE
typedef enum { UART_MODE_RAW, UART_MODE_TERMINAL } uart_mode_t;

// RING BUFFER
typedef struct {
	uint8_t bf[UART_BUFFER_SIZE];
	uint8_t head;
	uint8_t tail;
	//uint8_t count;
} ring_buffer_t;

// ESTADISTICAS DE RECEPCION
typedef struct {
	uint32_t rx;        // bytes recibidos OK
	uint32_t overrun;
	uint32_t framing;
	uint32_t parity;
	uint32_t noise;
	uint32_t rx_drop;
	uint32_t tx_drop;   // no entraron en el buffer de TX
} uart_stats_t;

// para acceder desde el main
extern volatile uart_stats_t uart_stats[UART_INSTANCES];

// INIT
void 	uart_init(uint8_t n, uint32_t baudrate, uart_mode_t mode);
void 	uart_enable_irq(uint8_t n);

// ISR
void 	uart_irq_handler(uint8_t uart);
#define ISR_ON_MAIN 1

// READ
bool	uart_read_byte(uint8_t n, uint8_t *c);
char 	uart_getc(uint8_t n);
uint8_t uart_eol_received(uint8_t n);
size_t 	uart_readline(uint8_t n, char *ptr);

// WRITE
bool 	uart_putc(uint8_t n, uint8_t c);
size_t 	uart_write(uint8_t n, const char *ptr);
size_t 	uart_write_blocking(uint8_t n, const char *ptr);
#define uart_puts(uart, str) uart_write(uart, str)

// UTILS
size_t uart_tx_free(uint8_t n);

// IMPLEMENTAR A FUTURO
//#define PRINTF  printf
//#define SCANF   scanf
//#define PUTCHAR putchar
//#define GETCHAR getchar

#endif /* UART_LITE_H_ */

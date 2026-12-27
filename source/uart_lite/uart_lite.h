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

// BUFFER SIZE
#define UART_BUFFER_SIZE	128
#define RING_BF_MASK		(UART_BUFFER_SIZE - 1)

// UART N INSTANCES
#ifndef UART_INSTANCES
#define UART_INSTANCES 2
#endif

// UART HANDLE
//typedef uint8_t	uart_handle_t;

// ECHO
#define ECHO_ENABLED 1

// RING BUFFER
typedef struct {
	char bf[UART_BUFFER_SIZE];
	uint8_t head;
	uint8_t tail;
	//uint8_t count;
} ring_buffer_t;

// INIT
void uart_init(uint8_t n, uint32_t baudrate);
void uart_enable_irq(uint8_t n);

// ISR
void uart_irq_handler(uint8_t uart);
#define ISR_ON_MAIN 1

// READ
uint8_t uart_eol_received(uint8_t n);
char uart_getc(uint8_t n);
size_t uart_readline(uint8_t n, char *ptr);

// WRITE
size_t uart_write_blocking(uint8_t n, const char *ptr);
size_t uart_write(uint8_t n, const char *ptr);
#define uart_puts(uart, str) uart_write(uart, str)

// IMPLEMENTAR A FUTURO
//#define PRINTF  printf
//#define SCANF   scanf
//#define PUTCHAR putchar
//#define GETCHAR getchar

#endif /* UART_LITE_H_ */

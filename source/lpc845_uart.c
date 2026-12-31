/*
 * Copyright 2016-2026 NXP
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/**
 * @file    LPC845_uart.c
 * @brief   Application entry point.
 */
#include <stdio.h>
#include "board.h"
#include "peripherals.h"
#include "pin_mux.h"
#include "clock_config.h"
#include "fsl_debug_console.h"
/* TODO: insert other include files here. */
#include "fsl_swm.h"
#include "fsl_usart.h"
#include <string.h>
#include "uart_lite/uart_lite.h"
/* TODO: insert other definitions and declarations here. */
//#define UART0_TX_PIN	25
//#define UART0_RX_PIN	24
//#define UART1_TX_PIN	7
//#define UART1_RX_PIN	12

/*
 * @brief   Application entry point.
 */
int main(void)
{
	// EL HARDWARE SE INICIALIZA EN EL MAIN
	BOARD_InitBootPins();
	BOARD_InitBootClocks();
	BOARD_InitBootPeripherals();
	// NO INICIALIZO DEBUG CONSOLE SI USO UART EN PINES 24 Y 25
	// BOARD_InitDebugConsole();

	// Mapeo pines TX y RX de UART
	// NOTA: Si voy a usar la UART0 en P0.24 Y P0.25,
	// y en InitBootPins tengo BOARD_InitDEBUG_UARTPins(),
	// no hace falta activar la UART0 de nuevo

	//CLOCK_EnableClock(kCLOCK_Swm);
	//SWM_SetMovablePinSelect(SWM0, kSWM_USART0_TXD, UART0_TX_PIN);
	//SWM_SetMovablePinSelect(SWM0, kSWM_USART0_RXD, UART0_RX_PIN);
	//CLOCK_DisableClock(kCLOCK_Swm);

	//CLOCK_Select(kUART0_Clk_From_MainClk);

	uart_init(0, 9600U, UART_MODE_TERMINAL);

	char bf[UART_BUFFER_SIZE];
	char msg[96];
	uart_write(0, ">> ");

	while (1) {
		if (!uart_eol_received(0)) continue;
		uart_write(0, "\r\n");
		uart_readline(0, bf);

		if (strcmp(bf, "ping") == 0) uart_write(0, "< PONG\r\n");
		else if (strcmp(bf, "wait") == 0) SDK_DelayAtLeastUs(5000000U, SystemCoreClock);
		else if (strcmp(bf, "stats") == 0) {
			snprintf(msg, sizeof(msg), "rx=%lu ovr=%lu rxd=%lu txd=%lu\r\n",
				(unsigned long)uart_stats[0].rx, (unsigned long)uart_stats[0].overrun,
				(unsigned long)uart_stats[0].rx_drop, (unsigned long)uart_stats[0].tx_drop);
			uart_write(0, msg);
		}
		else if (bf[0] != '\0') uart_write(0, "< NACK\r\n");

		uart_write(0, ">> ");
	}
}

void USART0_IRQHandler(void)
{
	uart_irq_handler(0);
	SDK_ISR_EXIT_BARRIER;
}

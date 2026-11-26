/// @file

#pragma once

#include "./Utils.hpp"
#include "./Time.hpp"


namespace STM32T::Adapter
{
	/// Based on HAL_StatusTypeDef but could be exapnded to other exotic states
	enum class Status : uint8_t
	{
		Ok,
		Error,
		Busy,
		Timeout
	};
	
	#ifdef HAL_UART_MODULE_ENABLED
	/// An adapter for a UART interface.
	class UART
	{
	protected:
		UART_HandleTypeDef *p_huart;
		bool m_useIT;
		
	public:
		UART(UART_HandleTypeDef *huart, bool useIT) : p_huart(huart), m_useIT(useIT) {}
		
		[[gnu::always_inline]] bool hasAsync() const { return m_useIT; }
		
		Status setBaud(uint32_t baud)
		{
			p_huart->Init.BaudRate = baud;
			return Status(HAL_UART_Init(p_huart));
		}
		
		void WaitSend(uint32_t timeout = STM32T_UART_TX_TIMEOUT) const
		{
			const uint32_t start = HAL_GetTick();
			while (p_huart->gState == HAL_UART_STATE_BUSY_TX)
				if (Time::Elapsed_Tick(start, timeout))
					break;
		}
		
		Status Send(const uint8_t *buf, uint16_t len, uint32_t timeout = STM32T_UART_TX_TIMEOUT) const
		{
			WaitSend();
			return Status(HAL_UART_Transmit(p_huart, buf, len, timeout));
		}
		
		Status SendAsync(const uint8_t *buf, uint16_t len) const
		{
			if (!hasAsync())
				return Send(buf, len);
			else
			{
				WaitSend();
				return Status(HAL_UART_Transmit_IT(p_huart, buf, len));
			}
		}
		
		void PrepareReceive() const { __HAL_UART_CLEAR_OREFLAG(p_huart); }
		
		Status Receive(uint8_t *buf, uint16_t len, uint32_t timeout) const { return Status(HAL_UART_Receive(p_huart, buf, len, timeout)); }
		
		Status ReceiveAsync(uint8_t *buf, uint16_t len) const { return Status(HAL_UART_Receive_IT(p_huart, buf, len)); }
	};
	#endif	// HAL_UART_MODULE_ENABLED
}

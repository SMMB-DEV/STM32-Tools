/// @file

#pragma once

#include "./Utils.hpp"
#include "./Time.hpp"

#include <bitset>

namespace STM32T::Adapter
{
	/// Based on HAL_StatusTypeDef but could be exapnded to more specific states
	enum class Status : uint8_t
	{
		Ok,
		Error,
		Busy,
		Timeout
	};
	
	class UART
	{
	public:
		virtual ~UART() {}
		
		virtual bool hasAsync() const = 0;
		virtual Status setBaud(uint32_t baud) = 0;
		virtual void WaitSend(uint32_t timeout = STM32T_UART_TX_TIMEOUT) const = 0;
		virtual Status Send(const uint8_t *buf, uint16_t len, uint32_t timeout = STM32T_UART_TX_TIMEOUT) const = 0;
		virtual Status SendAsync(const uint8_t *buf, uint16_t len) const = 0;
		virtual void PrepareReceive() const = 0;
		virtual Status Receive(uint8_t *buf, uint16_t len, uint32_t timeout) const = 0;
		virtual Status ReceiveAsync(uint8_t *buf, uint16_t len) const = 0;
	};
	
	#ifdef HAL_UART_MODULE_ENABLED
	/// An adapter for a UART interface.
	class UARTHandle : public UART
	{
	protected:
		UART_HandleTypeDef *p_huart;
		bool m_useIT;
		
	public:
		UARTHandle(UART_HandleTypeDef *huart, bool useIT) : p_huart(huart), m_useIT(useIT) {}
		
		[[gnu::always_inline]] bool hasAsync() const override { return m_useIT; }
		
		Status setBaud(uint32_t baud) override
		{
			p_huart->Init.BaudRate = baud;
			return Status(HAL_UART_Init(p_huart));
		}
		
		void WaitSend(uint32_t timeout = STM32T_UART_TX_TIMEOUT) const override
		{
			const uint32_t start = HAL_GetTick();
			while (p_huart->gState == HAL_UART_STATE_BUSY_TX)
				if (Time::Elapsed_Tick(start, timeout))
					break;
		}
		
		Status Send(const uint8_t *buf, uint16_t len, uint32_t timeout = STM32T_UART_TX_TIMEOUT) const override
		{
			WaitSend();
			return Status(HAL_UART_Transmit(p_huart, buf, len, timeout));
		}
		
		Status SendAsync(const uint8_t *buf, uint16_t len) const override
		{
			if (!hasAsync())
				return Send(buf, len);
			else
			{
				WaitSend();
				return Status(HAL_UART_Transmit_IT(p_huart, buf, len));
			}
		}
		
		void PrepareReceive() const override { __HAL_UART_CLEAR_OREFLAG(p_huart); }
		
		Status Receive(uint8_t *buf, uint16_t len, uint32_t timeout) const override { return Status(HAL_UART_Receive(p_huart, buf, len, timeout)); }
		
		Status ReceiveAsync(uint8_t *buf, uint16_t len) const override { return Status(HAL_UART_Receive_IT(p_huart, buf, len)); }
	};
	#endif	// HAL_UART_MODULE_ENABLED
	
	class UARTEmul : public UART
	{
	public:
		enum class Parity : uint8_t { None, Even, Odd, Mark, Space };
		enum class StopBits : uint8_t { One, OneAndHalf, Two };
		
	protected:
		static constexpr size_t MAX_BITS = 12;
		
		IO m_tx, m_rx;
		bool m_useIT = false;
		uint32_t m_baud;
		uint8_t m_dataBits;
		Parity m_parity = Parity::None;
		StopBits m_stopBits = StopBits::One;
		
	public:
		/**
		* @param	dataBits	Will be clamped to [5, 8]
		*/
		UARTEmul(IO &&tx, IO &&rx, uint32_t baud, uint8_t dataBits = 8) : m_tx(std::move(tx)), m_rx(std::move(rx)),
			m_baud(baud), m_dataBits(std::clamp(dataBits, 5_u8, 8_u8)) {}
		
		[[gnu::always_inline]] bool hasAsync() const override { return m_useIT; }
		
		Status setBaud(uint32_t baud) override
		{
			if (!baud)
				return Status::Error;
			
			m_baud = baud;
			return Status::Ok;
		}
		
		void WaitSend(uint32_t timeout = STM32T_UART_TX_TIMEOUT) const override {}
		
		Status Send(const uint8_t *buf, uint16_t len, uint32_t timeout = STM32T_UART_TX_TIMEOUT) const override
		{
			WaitSend();
			
			const uint8_t BITS = 1 + m_dataBits + (m_parity != Parity::None) + 1;	// todo: handle 1.5/2 stop bits
			const Time::cycle_t bit_time = (STM32T_TIME_CLK) / m_baud;
			
			uint8_t states[MAX_BITS] = { 16 };	// Start bit
			states[BITS - 1] = 0;			// Stop bit
			
			Time::cycle_t start = Time::GetCycle();
			
			for (size_t s = 0; s < len; ++s)
			{
				uint8_t ch = buf[s];
				const uint8_t byte = ch & (0xFF >> (8 - m_dataBits));
				
				for (uint8_t i = 1; i <= m_dataBits; ++i)
				{
					states[i] = ch & 1_u8 ? 0 : 16;
					ch >>= 1;
				}
				
				switch (m_parity)
				{
					case Parity::Even:
					{
						states[1 + m_dataBits] = parity(byte) ? 0 : 16;
						break;
					}
					
					case Parity::Odd:
					{
						states[1 + m_dataBits] = !parity(byte) ? 0 : 16;
						break;
					}
					
					case Parity::Mark:
					{
						states[1 + m_dataBits] = 0;
						break;
					}
					
					case Parity::Space:
					{
						states[1 + m_dataBits] = 16;
						break;
					}
				}
				
				// If the baud rate is too high or the calculations above take too long, the timing of the bits will be incorrect.
				// Reordering the loop and/or reseting `start` before the loop can marginally increase the baud rate limit while adding a dead time between bytes.
				for (uint8_t i = 0; i < BITS; ++i)
				{
					[[clang::always_inline]] Time::WaitAfter(start, bit_time);
					start += bit_time;
					m_tx.cp_port->BSRR = m_tx.c_pin << states[i];
				}
			}
			
			Time::WaitAfter(start, bit_time);
			
			return Status::Ok;
		}
		
		Status SendAsync(const uint8_t *buf, uint16_t len) const override
		{
			return Send(buf, len);
		}
		
		void PrepareReceive() const override {}
		
		Status Receive(uint8_t *buf, uint16_t len, uint32_t timeout) const override
		{
			const Time::tick_t start = HAL_GetTick();
			const uint8_t BITS = 1 + m_dataBits + (m_parity != Parity::None) + 1;	// todo: handle 1.5/2 stop bits
			const Time::cycle_t bit_time = (STM32T_TIME_CLK) / m_baud;
			
			std::bitset<MAX_BITS> bits;
			
			while (len--)
			{
				if (!m_rx.Wait(0, Time::Remaining_Tick(start, timeout)))
					return Status::Timeout;
				
				auto byte_start = Time::GetCycle() - STM32T_TIME_GET_CYCLE_OFFSET;
				
				Time::WaitAfter(byte_start, bit_time / 2);
				byte_start += bit_time / 2;
				bits[0] = m_rx.ReadFast();
				
				for (uint8_t i = 1; i < BITS; ++i)
				{
					Time::WaitAfter(byte_start, bit_time);
					byte_start += bit_time;
					bits[i] = m_rx.ReadFast();
				}
				
				if (bits[0] != 0 || bits[BITS - 1] != 1)
					return Status::Error;
				
				const uint16_t mask = 0xFFFE & (0xFFFF >> (16 - (BITS - 1 - (m_parity != Parity::None))));		// data + parity
				switch (m_parity)
				{
					case Parity::Even:
					{
						if (parity(bits.to_ulong() & mask) != 0)
							return Status::Error;
						
						break;
					}
					
					case Parity::Odd:
					{
						if (parity(bits.to_ulong() & mask) != 1)
							return Status::Error;
						
						break;
					}
					
					case Parity::Mark:
					{
						if (bits[BITS - 1 - 1] != 1)
							return Status::Error;
						
						break;
					}
					
					case Parity::Space:
					{
						if (bits[BITS - 1 - 1] != 0)
							return Status::Error;
						
						break;
					}
				}
				
				assert(m_dataBits <= 8);
				*buf++ = (bits.to_ulong() >> 1) & (0xFF >> (8 - m_dataBits));
			}
			
			return Status::Ok;
		}
		
		Status ReceiveAsync(uint8_t *buf, uint16_t len) const override
		{
			return Status::Error;
		}
	};
}

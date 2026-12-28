/**
* @file
* @brief Logging library with printf formatting, multiple sinks, logging levels, etc. See STM32T::Log for more information.
*/

#pragma once

#include "./Core/strv.hpp"
#include "./Core/Time.hpp"
#include "./Core/Utils.hpp"
#include "./Versioning.hpp"
#include "./IO.hpp"

#include <cstdio>



static_assert(STM32T::VER < STM32T::Version(0, 5, 0), "Deprecated macros must be removed!");

/**
* @deprecated Has no effect. Will be removed in v0.5.0.
* @hideinitializer
*/
#define STM32T_SYS_WRITE_GPIO(PORT, PIN, BAUD) \
static_assert(0, "STM32T_SYS_WRITE_GPIO is obsolete and has no effect. It will be removed in v0.5.0." \
	"\nInclude \"Retarget.hpp\" in exactly one translation unit and define \"STM32T_RT\" before it." \
	"\nThen call STM32T::RT::AddHandler(STM32T::Log::default_output_gpio) and STM32T::Log::SetGPIOConfig() or provide your own custom handler." \
	"\nAlso, the compiler options for STDOUT and STDERR can be disabled.");

/**
* @deprecated Has no effect. Will be removed in v0.5.0.
* @hideinitializer
*/
#define STM32T_SYS_WRITE_ITM \
static_assert(0, "STM32T_SYS_WRITE_ITM is obsolete and has no effect. It will be removed in v0.5.0." \
	"\nInclude \"Retarget.hpp\" in exactly one translation unit and define \"STM32T_RT\" before it." \
	"\nThen call STM32T::RT::AddHandler(STM32T::Log::default_output_itm) or provide your own custom handler." \
	"\nAlso, the compiler options for STDOUT and STDERR can be disabled.");

/**
* @deprecated Has no effect. Will be removed in v0.5.0.
* @hideinitializer
*/
#define STM32T_SYS_WRITE_UART(PHUART) \
static_assert(0, "STM32T_SYS_WRITE_UART is obsolete and has no effect. It will be removed in v0.5.0." \
	"\nInclude \"Retarget.hpp\" in exactly one translation unit and define \"STM32T_RT\" before it." \
	"\nThen call STM32T::RT::AddHandler(STM32T::Log::default_output_uart) and STM32T::Log::SetUARTHandle() or provide your own custom handler." \
	"\nAlso, the compiler options for STDOUT and STDERR can be disabled.");

/**
* @deprecated Has no effect. Will be removed in v0.5.0.
* @hideinitializer
*/
#define STM32T_SYS_WRITE_UART_DMA(PHUART) \
static_assert(0, "STM32T_SYS_WRITE_UART_DMA is obsolete and has no effect. It will be removed in v0.5.0." \
	"\nInclude \"Retarget.hpp\" in exactly one translation unit and define \"STM32T_RT\" before it." \
	"\nThen call STM32T::RT::AddHandler(STM32T::Log::default_output_uart_dma) and STM32T::Log::SetUARTHandle() or provide your own custom handler." \
	"\nAlso, the compiler options for STDOUT and STDERR can be disabled.");

/**
* @deprecated Has no effect. Will be removed in v0.5.0.
* @hideinitializer
*/
#define STM32T_SYS_WRITE_USB \
static_assert(0, "STM32T_SYS_WRITE_USB is obsolete and has no effect. It will be removed in v0.5.0." \
	"\nInclude \"Retarget.hpp\" in exactly one translation unit and define \"STM32T_RT\" before it." \
	"\nThen call STM32T::RT::AddHandler(STM32T::Log::default_output_vcp) or provide your own custom handler." \
	"\nAlso, the compiler options for STDOUT and STDERR can be disabled.");

/**
* @deprecated Has no effect. Will be removed in v0.5.0.
* @hideinitializer
*/
#define STM32T_LOG_SYS_WRITE \
static_assert(0, "STM32T_LOG_SYS_WRITE is obsolete and has no effect. It will be removed in v0.5.0." \
	"\nInclude \"Retarget.hpp\" in exactly one translation unit and define \"STM32T_RT\" before it." \
	"\nAlso, the compiler options for STDOUT and STDERR can be disabled.");

/**
* @deprecated Has no effect. Will be removed in v0.5.0.
* @hideinitializer
*/
#define STM32T_SYS_WRITE \
static_assert(0, "STM32T_SYS_WRITE is obsolete and has no effect. It will be removed in v0.5.0." \
	"\nInclude \"Retarget.hpp\" in exactly one translation unit and define \"STM32T_RT\" before it." \
	"\nAlso, the compiler options for STDOUT and STDERR can be disabled.");



/**
* Contains logging utilities
*
* You can use the @ref Logger class to create a "static" or "dynamic" logger.
* Each logger has a level, a name, a timestamp formatter, and one or more outputs (sinks).
* They also support printf-style formatting (with `"b"`/`"B"` added for binary formatting and `"q"`/`"Q"` for arrays).
*
* The output format of loggers is currently fixed:
*
* ```log
* [Timestamp][Level][Module name (if present)]: Log message
* ```
*
* Examples: @ref Log_Static_Example.cpp, @ref Log_Dynamic_Example.cpp
*
* ### Default logger
*
* There is always a @ref g_defaultLogger "default static logger" which is disabled.
* If you don't need multiple logging modules or simply want a main logging module, you can use the default logger.
*
* You can use the @ref default_log_macros "STM32T_DEFAULT_LOG_XXX" macros to change the attributes of the default logger
* (including setting the level to something other than @ref Level::None which enables the logger).
*
* Example: @ref Log_Default_Example.cpp
* @see default_log_macros
*
* ### Default outputs
*
* The outputs of a logger must be of type @ref output_t.
* @see predef_log_outputs
*
* By default all loggers use @ref default_output_stdout as their only sink.
* You can of course use your own custom output (e.g. to log to an SD card).
* @see Retarget.hpp
*/
namespace STM32T::Log
{
	/**
	* Specifies the logging level.
	* Messages are displayed up to the set level. For example a logger with @ref Level::Warning doesn't show @ref Level::Info messages.
	*/
	enum class Level : uint8_t
	{
		None,		///< Disables the logger. Logging messages with this level disables formatting.
		Fatal,		///< For unrecoverable conditions (calls the @ref Logger::fatal_handler "fatal handler")
		Error,		///< For errors (calls the @ref Logger::error_handler "error handler")
		Warning,	///< For warnings
		Info,		///< For general information
		Debug,		///< For debug messages (usually not shown to the user)
		Max = 255
	};
	
	inline strv LevelStr(Level level)
	{
		switch (level)
		{
			case Level::None:		return "None "sv;
			case Level::Fatal:		return "Fatal"sv;
			case Level::Error:		return "Error"sv;
			case Level::Warning:	return "Warn "sv;
			case Level::Info:		return "Info "sv;
			case Level::Debug:		return "Debug"sv;
			default:				return " ??? "sv;
		}
	}
	
	using timestamp_t = const char * (*)();
	using handler_t = void (*)();
	using output_t = void (*)(strv data, bool last_chunk);	///< Function pointer for log outputs
	
	inline const char * default_timestamp()
	{
		static char str[10 + 1];
		
		sprintf(str, "%10u", HAL_GetTick());
		return str;
	}
	
	/**
	* @defgroup predef_log_outputs Predefined logger outputs
	* @brief These can be used as outputs for @ref Logger "loggers" and for @ref Retarget.hpp "retargeting" `stdout`, `stderr`, etc.
	*/
	
	/**
	* Writes to `stdout`.
	* @ingroup predef_log_outputs
	*/
	inline void default_output_stdout(strv data, bool last_chunk)
	{
		fwrite(data.data(), 1, data.size(), stdout);
		
		if (last_chunk)
			fflush(stdout);
	}
	
	template <size_t SIZE, bool DOUBLE_BUFFER>
	struct Buffer
	{
		char data[DOUBLE_BUFFER + 1][SIZE];
		size_t index = 0;
		bool second = false;
	};
	
	template <size_t SIZE, bool DOUBLE_BUFFER>
	inline void default_output_buffer(strv data, bool last_chunk, Buffer<SIZE, DOUBLE_BUFFER> *buf,
		void (*send)(const char *buf, size_t len), bool (*wait)())
	{
		// todo: Keep adding to the current buffer after a last chunk if the previous buffer hasn't been completely sent yet.
		
		if (buf->index)
		{
			if (buf->index + data.size() < SIZE)
			{
				std::memcpy(buf->data[buf->second] + buf->index, data.data(), data.size());
				buf->index += data.size();
				
				if (last_chunk)
				{
					if constexpr (DOUBLE_BUFFER)
						if (!wait())
							return;
					
					send(buf->data[buf->second], buf->index);
					buf->index = 0;
					buf->second ^= DOUBLE_BUFFER;
				}
				
				return;
			}
			
			const size_t copied = SIZE - buf->index;
			std::memcpy(buf->data[buf->second] + buf->index, data.data(), copied);
			
			if constexpr (DOUBLE_BUFFER)
				if (!wait())
					return;
			
			send(buf->data[buf->second], SIZE);
			buf->index = 0;
			buf->second ^= DOUBLE_BUFFER;
			data.remove_prefix(copied);
		}
		
		while (data.size() > SIZE)
		{
			if (!wait())
				return;
			
			send(data.data(), SIZE);
			data.remove_prefix(SIZE);
		}
		
		if (data.empty())
			return;
		
		if constexpr (!DOUBLE_BUFFER)
			if (!wait())
				return;
		
		std::memcpy(buf->data[buf->second], data.data(), data.size());
		
		if (last_chunk || data.size() == SIZE)
		{
			if constexpr (DOUBLE_BUFFER)
				if (!wait())
					return;
			
			send(buf->data[buf->second], data.size());
			buf->second ^= DOUBLE_BUFFER;
		}
		else
			buf->index = data.size();
	}
	
	struct GPIOConfig
	{
		enum Parity : uint8_t {None, Even, Odd, Mark, Space};
		
		GPIO_TypeDef *port;
		uint16_t pin;
		uint32_t baud;
		uint8_t data_bits;
		Parity parity;
	} inline _g_stdout_gpio;
	
	/// Sets the GPIO pin used in @ref default_output_gpio.
	inline void SetGPIOConfig(GPIO_TypeDef *port, uint16_t pin, uint32_t baud, uint8_t data_bits = 8, GPIOConfig::Parity parity = GPIOConfig::None)
	{
		_g_stdout_gpio.port = port;
		_g_stdout_gpio.pin = pin;
		_g_stdout_gpio.baud = baud;
		_g_stdout_gpio.data_bits = data_bits;
		_g_stdout_gpio.parity = parity;
	}
	
	/**
	* Emulates UART using GPIO.
	* @see SetGPIOConfig
	* @ingroup predef_log_outputs
	*/
	inline void default_output_gpio(strv data, bool last_chunk)
	{
		GPIO_TypeDef *const port = _g_stdout_gpio.port;
		const uint32_t pin = _g_stdout_gpio.pin;
		const Time::cycle_t BIT_TIME = (STM32T_TIME_CLK) / _g_stdout_gpio.baud;
		const uint8_t dataBits = _g_stdout_gpio.data_bits, bits = 2 + dataBits + (_g_stdout_gpio.parity != GPIOConfig::None);	// todo: handle 2 stop bits
		
		uint8_t states[12] = { 16 };	// Start bit
		states[bits - 1] = 0;			// Stop bit
		
		Time::cycle_t start = Time::GetCycle();
		
		for (size_t s = 0; s < data.size(); ++s)
		{
			uint8_t ch = data[s];
			const uint8_t byte = ch & (0xFF >> (8 - dataBits));
			
			for (uint8_t i = 1; i <= dataBits; ++i)
			{
				states[i] = ch & 1_u8 ? 0 : 16;
				ch >>= 1;
			}
			
			switch (_g_stdout_gpio.parity)
			{
				case GPIOConfig::Even:
				{
					states[1 + dataBits] = parity(byte) ? 0 : 16;
					break;
				}
				
				case GPIOConfig::Odd:
				{
					states[1 + dataBits] = !parity(byte) ? 0 : 16;
					break;
				}
				
				case GPIOConfig::Mark:
				{
					states[1 + dataBits] = 0;
					break;
				}
				
				case GPIOConfig::Space:
				{
					states[1 + dataBits] = 16;
					break;
				}
			}
			
			// If the baud rate is too high or the calculations above take too long, the timing of the bits will be incorrect.
			// Reordering the loop and/or reseting `start` before the loop can marginally increase the baud rate limit while adding a dead time between bytes.
			for (uint8_t i = 0; i < bits; ++i)
			{
				[[clang::always_inline]] Time::WaitAfter(start, BIT_TIME);
				start += BIT_TIME;
				port->BSRR = pin << states[i];
			}
		}
		
		Time::WaitAfter(start, BIT_TIME);
	}
	
	#ifdef ITM
	/**
	* Needs a debugger.
	* @ingroup predef_log_outputs
	*/
	inline void default_output_itm(strv data, bool last_chunk)	// todo: Rewrite (Unlock and enable ITM, check DWT status if necessary)
	{
		// ITM enabled & ITM port #0 enabled
		if (READ_BIT(ITM->TCR, ITM_TCR_ITMENA_Msk) && READ_BIT(ITM->TER, 1u))
		{
			for (auto ch : data)
			{
				while (ITM->PORT[0].u32 == 0);
				ITM->PORT[0].u8 = ch;
			}
		}
	}
	#endif	// ITM
	
	#if defined(HAL_UART_MODULE_ENABLED) || defined(_DOXYGEN_)
	inline UART_HandleTypeDef *_g_huart = nullptr;
	
	/// Set the UART handle used in @ref default_output_uart and @ref default_output_uart_dma.
	inline void SetUARTHandle(UART_HandleTypeDef *huart) { _g_huart = huart; }
	
	/// Flushes outputs using UART. @see SetUARTHandle @ingroup predef_log_outputs
	inline void default_output_uart(strv data, bool last_chunk)
	{
		if (_g_huart)
			HAL_UART_Transmit(_g_huart, reinterpret_cast<const uint8_t *>(data.data()), data.size(), HAL_MAX_DELAY);
	}
	
	/// Flushes outputs using UART with IT. @see SetUARTHandle @ingroup predef_log_outputs
	template <size_t SIZE = 128, bool DOUBLE_BUFFER = true>
	inline void default_output_uart_it(strv data, bool last_chunk)
	{
		if (!_g_huart)
			return;
		
		static Buffer<SIZE, DOUBLE_BUFFER> s_buf{};
		
		default_output_buffer<SIZE, DOUBLE_BUFFER>(data, last_chunk, &s_buf,
			[](const char *buf, size_t len) { HAL_UART_Transmit_IT(_g_huart, reinterpret_cast<const uint8_t *>(buf), len); },
			[]()
			{
				while (_g_huart->gState == HAL_UART_STATE_BUSY_TX)
					;
				
				return true;
			});
	}
	
	/// Flushes outputs using UART with DMA. @see SetUARTHandle @ingroup predef_log_outputs
	template <size_t SIZE = 128, bool DOUBLE_BUFFER = true>
	inline void default_output_uart_dma(strv data, bool last_chunk)
	{
		if (!_g_huart)
			return;
		
		static Buffer<SIZE, DOUBLE_BUFFER> s_buf;
		
		default_output_buffer<SIZE, DOUBLE_BUFFER>(data, last_chunk, &s_buf,
			[](const char *buf, size_t len) { HAL_UART_Transmit_DMA(_g_huart, reinterpret_cast<const uint8_t *>(buf), len); },
			[]()
			{
				while (HAL_DMA_GetState(_g_huart->hdmatx) == HAL_DMA_STATE_BUSY)
					;
				
				return true;
			});
	}
	#endif	// HAL_UART_MODULE_ENABLED
	
	#if __has_include("usbd_cdc_if.h")
	#include "usbd_cdc_if.h"
	#define _STM32T_LOG_OUTPUT_VCP
	extern "C" USBD_HandleTypeDef hUsbDeviceFS;
	#endif	// __has_include("usbd_cdc_if.h")
	
	#if defined(_STM32T_LOG_OUTPUT_VCP) || defined(_DOXYGEN_)
	/// Writes to USB VCP only if USB_FS is enabled. @ingroup predef_log_outputs
	template <uint32_t TIMEOUT = 10>
	inline void default_output_vcp(strv data, bool last_chunk)
	{
		static Buffer<CDC_DATA_FS_MAX_PACKET_SIZE, true> s_buf;
		
		default_output_buffer(data, last_chunk, &s_buf, [](const char *buf, size_t len)
		{
			const USBD_CDC_HandleTypeDef *const hcdc = (USBD_CDC_HandleTypeDef*)hUsbDeviceFS.pClassData;
			
			const uint32_t start = HAL_GetTick();
			while (hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED
				&& CDC_Transmit_FS(const_cast<uint8_t *>(reinterpret_cast<const uint8_t *>(buf)), len) == USBD_BUSY
				&& HAL_GetTick() - start < TIMEOUT);
		},
		[]()
		{
			const USBD_CDC_HandleTypeDef *const hcdc = (USBD_CDC_HandleTypeDef*)hUsbDeviceFS.pClassData;
			
			uint32_t start = HAL_GetTick();
			while (hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED
				&& hcdc->TxState
				&& HAL_GetTick() - start < TIMEOUT);
			
			return hcdc->TxState == 0;
		});
	}
	#endif	// _STM32T_LOG_OUTPUT_VCP
	
	/// @todo	Add the option to log message without new line character.
	template <size_t OUTPUT_COUNT = 1>
	class Logger
	{
		static constexpr size_t MAX_VAR_LEN = 100;
		
	public:
		Level level;
		strv name;
		std::array<output_t, OUTPUT_COUNT> outputs;
		timestamp_t timestamp = default_timestamp;
		handler_t
			error_handler = nullptr,	///< Called when a message with @ref Level::Error is logged.
			fatal_handler = nullptr;	///< Called when a message with @ref Level::Fatal is logged.
		
		constexpr Logger(Level level, strv name) : level(level), name(name), outputs(std::array{default_output_stdout}) {}
		constexpr Logger(Level level, strv name, std::array<output_t, OUTPUT_COUNT> outputs) : level(level), name(name), outputs(outputs) {}
		
		constexpr Logger(Level level, strv name, timestamp_t timestamp) :
			level(level), name(name), outputs(std::array{default_output_stdout}), timestamp(timestamp) {}
		
		constexpr Logger(Level level, strv name, std::array<output_t, OUTPUT_COUNT> outputs, timestamp_t timestamp) :
			level(level), name(name), outputs(outputs), timestamp(timestamp) {}
		
		constexpr Logger(Level level, strv name, std::array<output_t, OUTPUT_COUNT> outputs, timestamp_t timestamp, handler_t error_handler, handler_t fatal_handler) :
			level(level), name(name), outputs(outputs), timestamp(timestamp), error_handler(error_handler), fatal_handler(fatal_handler) {}
		
		constexpr Logger Clone() const { return Logger(level, name, outputs, timestamp, error_handler, fatal_handler); }
		constexpr Logger Clone(strv name) const { return Logger(level, name, outputs, timestamp, error_handler, fatal_handler); }
		constexpr Logger Clone(Level level, strv name) const { return Logger(level, name, outputs, timestamp, error_handler, fatal_handler); }
		
		constexpr bool isEnabled() const { return level > Level::None; }
		constexpr bool isEnabled(const Level level) const { return this->level >= level; }
		
		void log(const Level level, const strv text) const
		{
			log(level, "%.*s", text.size(), text.data());	// fixme: An empty strv doesn't flush.
		}
		
		/// Does not check whether the logger is enabled.
		void log(const Level level, const char *fmt, ...) const
		{
			if (!isEnabled(level))
				return;
			
			va_list args;
			va_start(args, fmt);
			log(level, fmt, args);
			va_end(args);
		}
		
		/// @copydoc log
		void log(const Level level, const char *fmt, va_list args) const
		{
			if (!isEnabled(level))
				return;
			
			if (level > Level::None)
			{
				if (timestamp)
					dispatch_format(timestamp());
				
				if (level != Level::Max)
					dispatch_format(LevelStr(level));
				
				if (!name.empty())
					dispatch_format(name);
				
				dispatch_chunk(": "sv);
			}
			
			size_t written = 0;
			
			const char *p = fmt;
			for (; *p; p++)
			{
				if (*p != '%')
					continue;
				
				dispatch_chunk({fmt, (size_t)(p - fmt)});	// dispatch plain text
				written += p - fmt;
				
				const char *const start = p++;
					
				const strv
					flags		= extract_conv_spec("-+ #0"sv, p),
					flags_ex	= extract_conv_spec("^@"sv,  p),	// todo: Center-justified flag, Tertiary form flag
					field_width	= extract_conv_spec("*0123456789"sv, p),
					precision	= extract_conv_spec(".*0123456789"sv, p),
					modifier	= extract_conv_spec("hlLzjt"sv, p);
				
				enum class mod : uint8_t { hh, h, none, l, ll, j, z, t, L };
				
				mod modifier_type;
				
				if (modifier.empty())
					modifier_type = mod::none;
				else if (modifier == "hh"sv)
					modifier_type = mod::hh;
				else if (modifier == "h"sv)
					modifier_type = mod::h;
				else if (modifier == "z"sv)
					modifier_type = mod::z;
				else if (modifier == "ll"sv)
					modifier_type = mod::ll;
				else if (modifier == "l"sv)
					modifier_type = mod::l;
				else if (modifier == "j"sv)
					modifier_type = mod::j;
				else if (modifier == "t"sv)
					modifier_type = mod::t;
				else if (modifier == "L"sv)
					modifier_type = mod::L;
				else
					return;
				
				char spec[16];
				if (*p != 'q' && *p != 'Q')
				{
					const size_t spec_len = p + 1 - start;
					if (spec_len >= sizeof(spec))
						return;
					
					memcpy(spec, start, spec_len);
					spec[spec_len] = '\0';
				}
				
				fmt = p + 1;
				
				const bool has_field_width = field_width == "*"sv, has_precision = precision == ".*"sv;
				
				char var[MAX_VAR_LEN];
				int var_len = 0;
				
				switch (*p)
				{
					case 'd': case 'i':
					{
						switch (modifier_type)
						{
							case mod::l:	var_len = format<long>(var, spec, has_field_width, has_precision, args);						break;
							case mod::ll:	var_len = format<long long>(var, spec, has_field_width, has_precision, args);					break;
							case mod::j:	var_len = format<intmax_t>(var, spec, has_field_width, has_precision, args);					break;
							case mod::z:	var_len = format<std::make_signed_t<size_t>>(var, spec, has_field_width, has_precision, args);	break;
							case mod::t:	var_len = format<ptrdiff_t>(var, spec, has_field_width, has_precision, args);					break;
							case mod::hh:
							case mod::h:
							case mod::none:	var_len = format<int>(var, spec, has_field_width, has_precision, args);							break;
							default:		return;
						}
						
						break;
					}
					
					case 'u': case 'x': case 'X': case 'o':
					{
						switch (modifier_type)
						{
							case mod::l:	var_len = format<unsigned long>(var, spec, has_field_width, has_precision, args);					break;
							case mod::ll:	var_len = format<unsigned long long>(var, spec, has_field_width, has_precision, args);				break;
							case mod::j:	var_len = format<uintmax_t>(var, spec, has_field_width, has_precision, args);						break;
							case mod::z:	var_len = format<size_t>(var, spec, has_field_width, has_precision, args);							break;
							case mod::t:	var_len = format<std::make_unsigned_t<ptrdiff_t>>(var, spec, has_field_width, has_precision, args);	break;
							case mod::hh:
							case mod::h:
							case mod::none:	var_len = format<unsigned int>(var, spec, has_field_width, has_precision, args);					break;
							default:		return;
						}
						
						break;
					}
					
					case 'f': case 'F': case 'g': case 'G': case 'e': case 'E': case 'a': case 'A':
					{
						switch (modifier_type)
						{
							case mod::l:
							case mod::none:	var_len = format<double>(var, spec, has_field_width, has_precision, args);		break;
							case mod::L:	var_len = format<long double>(var, spec, has_field_width, has_precision, args);	break;
							default:		return;
						}
						
						break;
					}
					
					case 'c':
					{
						switch (modifier_type)
						{
							case mod::l:	var_len = format<wint_t>(var, spec, has_field_width, has_precision, args);	break;
							case mod::none:	var_len = format<int>(var, spec, has_field_width, has_precision, args);		break;
							default:		return;
						}
						
						break;
					}
					
					case 's':
					{
						if (modifier_type == mod::l)
							var_len = format<wchar_t *>(var, spec, has_field_width, has_precision, args);
						else if (modifier_type == mod::none)
						{
							if (strcmp(spec, "%s") == 0 || strcmp(spec, "%.*s") == 0)
							{
								int len = -1;
								if (has_precision)
									len = va_arg(args, int);
								
								const char *buf = va_arg(args, const char *);
								if (len < 0)
									len = std::strlen(buf);
								
								if (len > 0)
								{
									dispatch_chunk({buf, size_t(len)});
									written += len;
								}
							}
							else
								var_len = format<char *>(var, spec, has_field_width, has_precision, args);
						}
						else
							return;
						
						break;
					}
					
					case 'p':
					{
						if (modifier_type != mod::none)
							return;
						
						var_len = format<void *>(var, spec, has_field_width, has_precision, args);
						break;
					}
					
					case 'n':
					{
						if (!flags.empty() || !field_width.empty() || !precision.empty())
							return;
						
						switch (modifier_type)
						{
							case mod::hh:	*va_arg(args, signed char *) = written;					break;
							case mod::h:	*va_arg(args, short *) = written;						break;
							case mod::none:	*va_arg(args, int *) = written;							break;
							case mod::l:	*va_arg(args, long *) = written;						break;
							case mod::ll:	*va_arg(args, long long *) = written;					break;
							case mod::j:	*va_arg(args, intmax_t *) = written;					break;
							case mod::z:	*va_arg(args, std::make_signed_t<size_t> *) = written;	break;
							case mod::t:	*va_arg(args, ptrdiff_t *) = written;					break;
							default:		return;
						}
						
						break;
					}
					
					case '%':
					{
						if (strcmp(spec, "%%") != 0)	// must match
							return;
						
						dispatch_chunk("%", 1);
						written++;
						break;
					}
					
					case 'b': case 'B':	// Custom for binary - modifiers same as 'X'. Will be officially added in C++26.
					{
						static_warn(__cplusplus < 202611L, R"(C++26 has support for 'b'/"B")");
						
						int fw = 0, prec = 1;
						
						if (has_field_width)
							fw = va_arg(args, int);
						else
							field_width.to_num(fw);
						
						if (has_precision)
							prec = va_arg(args, int);
						else if (!precision.empty())
							precision.to_num(prec, 1);
						
						uintmax_t val;
						size_t size;
						
						switch (modifier_type)
						{
							case mod::l:	val = va_arg(args, unsigned long);						size = sizeof(unsigned long);		break;
							case mod::ll:	val = va_arg(args, unsigned long long);					size = sizeof(unsigned long long);	break;
							case mod::j:	val = va_arg(args, uintmax_t);							size = sizeof(uintmax_t);			break;
							case mod::z:	val = va_arg(args, size_t);								size = sizeof(size_t);				break;
							case mod::t:	val = va_arg(args, std::make_unsigned_t<ptrdiff_t>);	size = sizeof(ptrdiff_t);			break;
							
							default:
							{
								val = va_arg(args, unsigned int);
								
								switch (modifier_type)
								{
									case mod::h:	val = (unsigned short)(val);	size = sizeof(unsigned short);	break;
									case mod::hh:	val = (unsigned char)(val);		size = sizeof(unsigned char);	break;
									case mod::none:									size = sizeof(unsigned int);	break;
									default:		return;
								}
							}
						}
						
						size *= 8;
						
						const bool alt = flags.contains('#'), left = flags.contains('-');
						const char pad = (!precision.empty() || left || !flags.contains('0')) ? ' ' : '0';
						
						bool found = false;
						
						size_t i = 0;
						for (uintmax_t b = uintmax_t(1) << (size - 1); b && var_len < sizeof(var) - 1; b >>= 1, ++i)
						{
							if (!found)
							{
								if ((val & b) || size - i <= prec)
								{
									found = true;
									
									if (alt)
									{
										var[var_len++] = '0';
										var[var_len++] = *p;
									}
									
									while (prec > size && var_len < sizeof(var) - 1 - size)
									{
										var[var_len++] = '0';
										--prec;
									}
								}
								else
									continue;
							}
							
							var[var_len++] = (val & b) ? '1' : '0';
						}
						
						if (!found && prec > 0)
							var[var_len++] = '0';
						
						if (var_len < fw)
						{
							if (left)
							{
								while (var_len < fw && var_len < sizeof(var) - 1)
									var[var_len++] = pad;
							}
							else
							{
								const size_t len = std::min(size_t(fw) - var_len, sizeof(var) - 1 - var_len);
								std::fill_n(var + var_len, len, pad);
								dispatch_chunk({var + var_len, len});
							}
						}
						
						break;
					}
					
					// Custom for arrays - modifiers same as 'X'.
					// The argument must be a pointer type.
					// Field width specifies the number of elements in each line (default 16 - 0 for no limit). Precision specifies the number of elements.
					// Each element will be printed as 'x'/'X'. Flags and length modifiers apply to individual elements.
					case 'q': case 'Q':
					{
						int fw = 16;
						if (has_field_width)
							fw = va_arg(args, int);
						else
							field_width.to_num_raw(fw);
						
						if (fw < 0)
							fw *= -1;		// todo: Add '-' flag
						else if (fw == 0)
							fw = INT_MAX;
						
						int prec = -1;
						if (has_precision)
							prec = va_arg(args, int);
						else
							precision.to_num_raw(prec, 1);
						
						auto dispatch = [this, &var] <typename T> (const char *spec, int fw, int prec, const T *buf)
						{
							int len = prec;
							if (len < 0)
								for (len = 0; buf[len]; ++len);
							
							while (len > 0)
							{
								for (int n = 0; n < fw && len-- > 0; ++n, ++buf)
								{
									int var_len = snprintf(var, MAX_VAR_LEN, spec, sizeof(T) * 2, *buf);
									dispatch_chunk({var, size_t(var_len)});
									dispatch_chunk(" "sv);
								}
								
								if (len > 0)
									dispatch_chunk("\n"sv);
							}
						};
						
						const auto spec_len = snprintf(spec, sizeof(spec), "%%%.*s.*%.*s%c",
							flags.size(), flags.data(), modifier.size(), modifier.data(), *p == 'q' ? 'x' : 'X');
						
						if (spec_len >= sizeof(spec))
							return;
						
						switch (modifier_type)
						{
							case mod::hh:	dispatch(spec, fw, prec, va_arg(args, unsigned char *));					break;
							case mod::h:	dispatch(spec, fw, prec, va_arg(args, unsigned short *));					break;
							case mod::none:	dispatch(spec, fw, prec, va_arg(args, unsigned int *));						break;
							case mod::l:	dispatch(spec, fw, prec, va_arg(args, unsigned long *));					break;
							case mod::ll:	dispatch(spec, fw, prec, va_arg(args, unsigned long long *));				break;
							case mod::j:	dispatch(spec, fw, prec, va_arg(args, uintmax_t *));						break;
							case mod::z:	dispatch(spec, fw, prec, va_arg(args, size_t *));							break;
							case mod::t:	dispatch(spec, fw, prec, va_arg(args, std::make_unsigned_t<ptrdiff_t> *));	break;
							default:		return;
						}	
						
						break;
					}
					
					case 'k': case 'm': case 'r': case 'v': case 'w': case 'y':
					default:
						return;
				}
				
				if (var_len < 0)
					return;
				else if (var_len > 0)
				{
					dispatch_chunk({var, std::min((size_t)var_len, sizeof(var) - 1)});
					written += std::min((size_t)var_len, sizeof(var) - 1);
					
					if (var_len >= sizeof(var))
					{
						dispatch_chunk("..."sv);
						written += 3;
					}
				}
			}
			
			if (const size_t rem = p - fmt)
				dispatch_chunk({fmt, rem}, level == Level::None);
			
			if (level != Level::None)
				dispatch_chunk("\n"sv, true);
			
			if (level == Level::Error && error_handler)
				error_handler();
			
			if (level == Level::Fatal && fatal_handler)
				fatal_handler();
		}
		
		template <class... Args>
		void n(const char *fmt, Args... args) const { if (isEnabled()) log(Level::None, fmt, args...); }
		
		template <class... Args>
		void f(const char *fmt, Args... args) const { log(Level::Fatal, fmt, args...); }
		
		template <class... Args>
		void e(const char *fmt, Args... args) const { log(Level::Error, fmt, args...); }
		
		template <class... Args>
		void w(const char *fmt, Args... args) const { log(Level::Warning, fmt, args...); }
		
		template <class... Args>
		void i(const char *fmt, Args... args) const { log(Level::Info, fmt, args...); }
		
		template <class... Args>
		void d(const char *fmt, Args... args) const { log(Level::Debug, fmt, args...); }
		
	private:
		void dispatch_chunk(strv data, bool last = false) const
		{
			for (auto out : outputs)
				if (out)
					out(data, last);
		}
		
		void dispatch_format(strv format) const
		{
			dispatch_chunk("["sv);
			dispatch_chunk(format);
			dispatch_chunk("]"sv);
		}
		
		static strv extract_conv_spec(const strv chars, const char * &p)
		{
			const char *const start = p;
			while (chars.contains(*p))
				++p;
			
			return {start, size_t(p - start)};
		}
		
		template <typename T> requires std::is_arithmetic_v<T> || std::is_pointer_v<T>
		static int format(char *const var, const char *const spec, const bool has_field_width, const bool has_precision, va_list& args)
		{
			int field_width;
			if (has_field_width)
				field_width = va_arg(args, int);
			
			int precision;
			if (has_precision)
				precision = va_arg(args, int);
			
			if (has_field_width && has_precision)
				return snprintf(var, MAX_VAR_LEN, spec, field_width, precision, va_arg(args, T));
			else if (has_field_width)
				return snprintf(var, MAX_VAR_LEN, spec, field_width, va_arg(args, T));
			else if (has_precision)
				return snprintf(var, MAX_VAR_LEN, spec, precision, va_arg(args, T));
			else
				return snprintf(var, MAX_VAR_LEN, spec, va_arg(args, T));
		}
	};
	
	/**
	* @defgroup default_log_macros Default logger macros
	* Define these macros before including @ref Log.hpp to customize the default logger.
	*/
	
	#ifndef STM32T_DEFAULT_LOG_LEVEL
	/// @ingroup default_log_macros
	#define	STM32T_DEFAULT_LOG_LEVEL			Level::None
	#endif
	
	#ifndef STM32T_DEFAULT_LOG_NAME
	/// @ingroup default_log_macros
	#define	STM32T_DEFAULT_LOG_NAME				""sv
	#endif
	
	#ifndef STM32T_DEFAULT_LOG_OUTPUT
	/// @ingroup default_log_macros
	#define	STM32T_DEFAULT_LOG_OUTPUT			std::array{default_output_stdout}
	#endif
	
	#ifndef STM32T_DEFAULT_LOG_TIMESTAMP
	/// @ingroup default_log_macros
	#define	STM32T_DEFAULT_LOG_TIMESTAMP		default_timestamp
	#endif
	
	#ifndef STM32T_DEFAULT_LOG_ERROR_HANDLER
	/// @ingroup default_log_macros
	/// Is called (if specified) whenever a message with log level @ref STM32T::Log::Level::Error is logged.
	#define	STM32T_DEFAULT_LOG_ERROR_HANDLER	nullptr
	#endif
	
	#ifndef STM32T_DEFAULT_LOG_FATAL_HANDLER
	/// @ingroup default_log_macros
	/// Is called (if specified) whenever a message with log level @ref STM32T::Log::Level::Fatal is logged.
	#define	STM32T_DEFAULT_LOG_FATAL_HANDLER	&Error_Handler
	#endif
	
	/// Default logger object
	inline constexpr Logger g_defaultLogger(STM32T_DEFAULT_LOG_LEVEL, STM32T_DEFAULT_LOG_NAME, STM32T_DEFAULT_LOG_OUTPUT, STM32T_DEFAULT_LOG_TIMESTAMP,
		STM32T_DEFAULT_LOG_ERROR_HANDLER, STM32T_DEFAULT_LOG_FATAL_HANDLER);
	
	
	/**
	* @defgroup internal_log_macros Internal logger macros
	* Define these macros before including @ref Log.hpp to customize the internal logger.
	*/
	
	#ifndef STM32T_LOG_INTERNAL_LEVEL
	/// @ingroup internal_log_macros
	#define	STM32T_LOG_INTERNAL_LEVEL			Level::None
	#endif
	
	#ifndef STM32T_LOG_INTERNAL_NAME
	/// @ingroup internal_log_macros
	#define	STM32T_LOG_INTERNAL_NAME			"INT"sv
	#endif
	
	#ifndef STM32T_LOG_INTERNAL_OUTPUT
	/// @ingroup internal_log_macros
	#define	STM32T_LOG_INTERNAL_OUTPUT			std::array{default_output_stdout}
	#endif
	
	#ifndef STM32T_LOG_INTERNAL_TIMESTAMP
	/// @ingroup internal_log_macros
	#define	STM32T_LOG_INTERNAL_TIMESTAMP		default_timestamp
	#endif
	
	#ifndef STM32T_LOG_INTERNAL_ERROR_HANDLER
	/// @ingroup internal_log_macros
	/// Is called (if specified) whenever a message with log level @ref STM32T::Log::Level::Error is logged.
	#define	STM32T_LOG_INTERNAL_ERROR_HANDLER	nullptr
	#endif
	
	#ifndef STM32T_LOG_INTERNAL_FATAL_HANDLER
	/// @ingroup internal_log_macros
	/// Is called (if specified) whenever a message with log level @ref STM32T::Log::Level::Fatal is logged.
	#define	STM32T_LOG_INTERNAL_FATAL_HANDLER	&Error_Handler
	#endif
	
	/// Internal logger object
	inline constexpr Logger g_internalLogger(STM32T_LOG_INTERNAL_LEVEL, STM32T_LOG_INTERNAL_NAME, STM32T_LOG_INTERNAL_OUTPUT, STM32T_LOG_INTERNAL_TIMESTAMP,
		STM32T_LOG_INTERNAL_ERROR_HANDLER, STM32T_LOG_INTERNAL_FATAL_HANDLER);
	
	template <const auto& logger = g_defaultLogger>
	[[gnu::always_inline]]
	constexpr inline bool IsEnabled()
	{
		return logger.isEnabled();
	}
	
	template <const auto& logger = g_defaultLogger>
	[[gnu::always_inline]]
	constexpr inline bool IsEnabled(const Level level)
	{
		return logger.isEnabled(level);
	}
	
	template <const Level level, const auto& logger, class... Args>
	[[gnu::always_inline]]
	void _LOG(const char *fmt, Args... args)
	{
		if constexpr (logger.isEnabled(level))
			logger.log(level, fmt, args...);
	}
	
	/// @brief @ref Log_Static_Example.cpp "Static" logging functions
	inline namespace DefLog
	{
		/**
		* Logs without any formatting or new line character by default. The logger and the specified @p level must be enabled.
		* @tparam	level	If set to Level::None, forces logging regardelss of the level.
		*/
		template <const Level level = Level::None, const auto& logger = g_defaultLogger, class... Args>
		[[gnu::always_inline]]
		inline void LOG_N(const char *fmt, Args... args)
		{
			if constexpr (logger.isEnabled() && logger.isEnabled(level))
				logger.log(Level::None, fmt, args...);
		}
		
		template <const auto& logger = g_defaultLogger, class... Args>
		[[gnu::always_inline]]
		void LOG_F(const char *fmt, Args... args) { _LOG<Level::Fatal, logger>(fmt, args...); }
		
		template <const auto& logger = g_defaultLogger, class... Args>
		[[gnu::always_inline]]
		void LOG_E(const char *fmt, Args... args) { _LOG<Level::Error, logger>(fmt, args...); }
		
		template <const auto& logger = g_defaultLogger, class... Args>
		[[gnu::always_inline]]
		void LOG_W(const char *fmt, Args... args) { _LOG<Level::Warning, logger>(fmt, args...); }
		
		template <const auto& logger = g_defaultLogger, class... Args>
		[[gnu::always_inline]]
		void LOG_I(const char *fmt, Args... args) { _LOG<Level::Info, logger>(fmt, args...); }
		
		template <const auto& logger = g_defaultLogger, class... Args>
		[[gnu::always_inline]]
		void LOG_D(const char *fmt, Args... args) { _LOG<Level::Debug, logger>(fmt, args...); }
		
		template <const Level level = Level::None, const auto& logger = g_defaultLogger, class... Args>
		[[gnu::always_inline]]
		void LOG(const char *fmt, Args... args) { _LOG<level, logger>(fmt, args...); }
		
		template <const Level level = Level::None, const auto& logger = g_defaultLogger>
		[[deprecated("Use the normal log functions with the \"%.*hhQ\" format specifier. Will be removed in v0.7.0.")]]
		inline void LOGA(const uint8_t *arr, size_t len, const size_t line_count = 16, strv sep = " "sv, strv prefix = ""sv)
		{
			if constexpr (logger.isEnabled() && logger.isEnabled(level))
			{
				while (len)
				{
					for (size_t i = 0; len && i < line_count; ++i, --len)
					{
						logger.log(Level::None, prefix);
						LOG_N<level, logger>("%02X", *arr++);
						logger.log(Level::None, sep);
					}
					
					LOG_N<level, logger>("\n");
				}
			}
		}
		
		template <const Level level = Level::None, const auto& logger = g_defaultLogger, size_t N>
		[[deprecated("Use the normal log functions with the \"%.*hhQ\" format specifier. Will be removed in v0.7.0.")]]
		inline void LOGA(const uint8_t (&arr)[N], const size_t line_count = 16, strv sep = " "sv, strv prefix = ""sv)
		{
			LOGA<level, logger>(arr, N, line_count, sep, prefix);
		}
		
		template <const Level level = Level::None, const auto& logger = g_defaultLogger>
		[[gnu::always_inline]]
		inline void LOGSEP()
		{
			LOG_N<level, logger>("--------------------------------------------------------------------------------\n");
		}
	}
	
	template <const Level level = Level::None, class... Args>
	[[gnu::always_inline]]
	inline void ILOG_N(const char *fmt, Args... args) { LOG_N<level, g_internalLogger>(fmt, args...); }
	
	template <class... Args>
	[[gnu::always_inline]]
	void ILOG_F(const char *fmt, Args... args) { LOG_F<g_internalLogger>(fmt, args...); }
	
	template <class... Args>
	[[gnu::always_inline]]
	void ILOG_E(const char *fmt, Args... args) { LOG_E<g_internalLogger>(fmt, args...); }
	
	template <class... Args>
	[[gnu::always_inline]]
	void ILOG_W(const char *fmt, Args... args) { LOG_W<g_internalLogger>(fmt, args...); }
	
	template <class... Args>
	[[gnu::always_inline]]
	void ILOG_I(const char *fmt, Args... args) { LOG_I<g_internalLogger>(fmt, args...); }
	
	template <class... Args>
	[[gnu::always_inline]]
	void ILOG_D(const char *fmt, Args... args) { LOG_D<g_internalLogger>(fmt, args...); }
	
	template <const Level level = Level::None, class... Args>
	[[gnu::always_inline]]
	void ILOG(const char *fmt, Args... args) { LOG<level, g_internalLogger>(fmt, args...); }
	
	template <const Level level = Level::None, const auto& logger = g_defaultLogger>
	inline void Startup()
	{
		if constexpr (logger.isEnabled() && logger.isEnabled(level))
		{
			LOG_N<level, logger>("\n\n\n--------------------------------------------------------------------------------\nStart!\n");
			
			strv ver = VER;
			LOG_N<level, logger>("\nSTM32T v%.*s\n", ver.size(), ver.data());
			
			const uint32_t version = HAL_GetHalVersion();	// major.minor.patch-rc
			const uint8_t major = version >> 24, minor = (version >> 16) & 0xFF, patch = (version >> 8) & 0xFF, rc = version & 0xFF;
			
			if (rc)
				LOG_N<level, logger>("HAL v%hhu.%hhu.%hhu-rc%hhu\n", major, minor, patch, rc);
			else
				LOG_N<level, logger>("HAL v%hhu.%hhu.%hhu\n", major, minor, patch);
			
			LOG_N<level, logger>("RevID: 0x%04X, DevID: 0x%03X, UID: 0x%08X%08X%08X\nHCLK: %.1f MHz\n",
				HAL_GetREVID(), HAL_GetDEVID(), HAL_GetUIDw0(), HAL_GetUIDw1(), HAL_GetUIDw2(), HAL_RCC_GetHCLKFreq() / 1'000'000.0);
			
			LOG_N<level, logger>("Cause of reset: %s\n\n", GetResetCause());
		}
	}
}



static_assert(STM32T::VER < STM32T::Version(0, 5, 0), "Deprecated code must be removed!");

namespace STM32T::Stdout
{
	/// @deprecated Will be removed in v0.5.0.
	template <bool B = false>
	inline void AddHandler(const Log::output_t logger)
	{
		static_assert(B, "STM32T::Stdout::AddHandler is obsolete and has no effect. It will be removed in v0.5.0. Use STM32T::RT::AddHandler instead.");
	}
	
	/// @deprecated Will be removed in v0.5.0.
	template <bool B = false>
	inline void RemoveHandler(const Log::output_t logger)
	{
		static_assert(B, "STM32T::Stdout::RemoveHandler is obsolete and has no effect. It will be removed in v0.5.0. Use STM32T::RT::RemoveHandler instead.");
	}
}

namespace STM32T::Stderr
{
	/// @deprecated Will be removed in v0.5.0.
	template <bool B = false>
	inline void AddHandler(const Log::output_t logger)
	{
		static_assert(B, "STM32T::Stderr::AddHandler is obsolete and has no effect. It will be removed in v0.5.0. Use STM32T::RT::AddHandler instead.");
	}
	
	/// @deprecated Will be removed in v0.5.0.
	template <bool B = false>
	inline void RemoveHandler(const Log::output_t logger)
	{
		static_assert(B, "STM32T::Stderr::RemoveHandler is obsolete and has no effect. It will be removed in v0.5.0. Use STM32T::RT::RemoveHandler instead.");
	}
}

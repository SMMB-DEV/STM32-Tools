/**
* @file
* Simple utilities for manipulating GPIO
*/

#pragma once

#include "./Core/Time.hpp"
#include "./Core/Utils.hpp"

#include <cassert>



namespace STM32T
{
	template <typename T>
	inline bool WaitOnPin(GPIO_TypeDef* const port, uint16_t pin, const bool desired_state, const T timeout, T(* const get_tick)() = HAL_GetTick)
	{
		static_assert(is_int_v<T>);
		
		const T start = get_tick();
		while (HAL_GPIO_ReadPin(port, pin) != desired_state)
		{
			if (get_tick() - start > timeout)
				return false;
		}
		
		return true;
	}
	
	inline bool WaitOnPin_us(GPIO_TypeDef* const port, const uint16_t pin, const bool desired_state, const uint16_t timeout)
	{
		const uint32_t start = Time::GetCycle();
		while (HAL_GPIO_ReadPin(port, pin) != desired_state)
		{
			if (Time::Elapsed_us(start, timeout))
				return false;
		}
		
		return true;
	}
	
	/// Base class for anything representing a GPIO pin.
	class _IO
	{
	public:
		bool activeLow;
		[[deprecated("Use activeLow instead.")]] bool &active_low = activeLow;
		
		_IO(bool activeLow = false) : activeLow(activeLow) {}
		_IO(const _IO &other) { activeLow = other.activeLow; }
		_IO(_IO &&other) { activeLow = other.activeLow; }
		
		_IO & operator=(const _IO &other) { activeLow = other.activeLow; return *this; }
		_IO & operator=(_IO &&other) { activeLow = other.activeLow; return *this; }
		
		virtual ~_IO() {}
		
		/// @return The input state of the pin.
		/// @note This might not be the same as the output state of the pin (e.g. output in OD mode).
		virtual bool Read() const = 0;
		
		/// @return The output state of the pin.
		virtual bool Check() const = 0;
		
		/// Sets the state of the pin without checking previous state.
		virtual void Set(bool state = true) = 0;
		
		/// @retval true if the state was actually changed.
		virtual bool SetCheck(bool state = true) = 0;
		
		/// Has the same effect as @ref Set "Set(false)".
		[[gnu::always_inline]] void Reset() { Set(false); }
		
		/**
		* Has the same effect as @ref SetCheck "SetCheck(false)".
		* @copydoc SetCheck
		*/
		[[gnu::always_inline]] bool ResetCheck() { return SetCheck(false); }
		
		[[gnu::always_inline]] virtual void Toggle() { Set(!Check()); }
		
		/**
		* Pulses the pin for the specified time (set/delay/reset).
		* @tparam	TIME	The underlying type for representing the time.
		* @param	time	The duration of the pulse.
		* @param	state	The type of pulse (<b>high</b>/low)
		* @param	delay	The delay function to use for @p time
		*/
		template <typename TIME>
		[[deprecated("Use other variant instead. Will be removed in v0.7.0.")]]
		void Pulse(const std::type_identity_t<TIME> time, bool state = true, Time::DelayFuncPtr<TIME> delay = HAL_Delay)
		{
			Set(state);
			delay(time);
			Set(!state);
		}
		
		/**
		* @copydoc Pulse
		* @tparam	DELAY	The delay function used
		*/
		template<auto DELAY = HAL_Delay, typename TIME = param_t<DELAY>>
		void Pulse(const std::type_identity_t<TIME> time, bool state = true)
		{
			Set(state);
			DELAY(time);
			Set(!state);
		}
		
		template<auto TICK = &HAL_GetTick, typename TIME = decltype(TICK())>
		void Tone(const std::type_identity_t<TIME> dur, const uint16_t freq = 2200)
		{
			const TIME start = TICK();
			
			if (!freq)	// just a delay
			{
				while (TICK() - start <= dur);
				return;
			}
			
			using per = Time::HighResClock::duration::period;
			using rep = Time::HighResClock::duration::rep;
			static_assert(per::num == 1);
			
			const Time::HighResClock::duration halfPeriod(rep(per::den / 2) / freq);
			auto tp = Time::HighResClock::now();
			
			while (TICK() - start <= dur)
			{
				Toggle();		// Generally faster than Set(). Also preserves the initial state of the pin.
				Time::HighResClock::sleep_after(tp, halfPeriod);
				tp += halfPeriod;
				
				Toggle();
				Time::HighResClock::sleep_after(tp, halfPeriod);
				tp += halfPeriod;
			}
		}
		
		template<typename TIME = uint32_t>
		[[deprecated("Use Pulse() instead. Will be removed in v0.7.0.")]]
		void Timed(const TIME time, Time::DelayFuncPtr<TIME> delay = HAL_Delay, bool state = true) { Pulse<TIME>(time, state, delay); }
		
		[[deprecated("Use XXXBuzzer::Error() instead. Will be removed in v0.7.0.")]]
		void Error(const uint8_t n = 3, const Time::tick_t time_high = 200, const Time::tick_t time_low = 200)
		{
			for (uint8_t i = 1; i < n ; ++i)
			{
				Pulse(time_high);
				HAL_Delay(time_low);
			}
			
			if (n)
				Pulse(time_high);
		}
		
		template<auto TICK = &HAL_GetTick, typename TIME = decltype(TICK())>
		bool Wait(const bool desired_state, const TIME timeout) const
		{
			const auto start = TICK();
			while (Read() != desired_state)
			{
				#ifdef STM32T_IWDG_TIMEOUT
				HAL_IWDG_Refresh(&hiwdg);
				#endif
				
				if (TICK() - start >= timeout)
					return false;
			}
			
			return true;
		}
		
		bool Wait_us(const bool desired_state, const Time::us_time_t timeout_us) const
		{
			const Time::cycle_t start = Time::GetCycle(), timeoutCycles = Time::usToCycles(timeout_us);
			
			while (Read() != desired_state)
			{
				if (Time::Elapsed_us(start, timeout_us))
					return false;
			}
			
			return true;
		}
		
		Time::tick_t CheckPulse(const bool desired_state, const Time::tick_t max, const Time::tick_t min = 0) const
		{
			Time::tick_t elapsed = 0;
			const Time::tick_t startTime = HAL_GetTick();
			
			while (Read() == desired_state)
			{
				if ((elapsed = HAL_GetTick() - startTime) > max)
					return 0;
			}
			
			if (elapsed < min)
				return 0;
			
			return elapsed;
		}
		
		Time::us_time_t CheckPulse_us(const bool desired_state, const Time::us_time_t max, const Time::us_time_t min = 0) const
		{
			Time::cycle_t elapsed = 0;
			const Time::cycle_t startCycle = Time::GetCycle(), minCycles = Time::usToCycles(min), maxCycles = Time::usToCycles(max);
			
			while (Read() == desired_state)
			{
				if ((elapsed = Time::GetCycle() - startCycle) >= maxCycles)
					return 0;
			}
			
			if (elapsed < minCycles)
				return 0;
			
			return Time::CyclesTo_us(elapsed);
		}
	};
	
	/// Represents a single GPIO pin
	class IO : public _IO
	{
	protected:
		static constexpr uint32_t GPIO_NUMBER = 16;
		
		static inline GPIO_TypeDef S_DUMMY_GPIO = {0};
		
	public:
		const uint16_t c_pin;
		GPIO_TypeDef *const cp_port;
		
		IO(GPIO_TypeDef* const Port, const uint16_t Pin, const bool activeLow = false) : _IO(activeLow), cp_port(Port), c_pin(Pin)
		{
			assert_param(IS_GPIO_PIN(c_pin));
		}
		
		IO(const IO&) = default;
		IO(IO&&) = default;
		
		static IO None(bool activeLow = false)
		{
			return IO(&S_DUMMY_GPIO, GPIO_PIN_0, activeLow);
		}
		
		static IO* NonePtr()
		{
			static IO S_IO{&S_DUMMY_GPIO, GPIO_PIN_0};
			return &S_IO;
		}
		
		[[gnu::always_inline]] bool Read() const override { return (cp_port->IDR & c_pin) ? !activeLow : activeLow; }
		
		[[gnu::always_inline]] bool Check() const override { return (cp_port->ODR & c_pin) ? !activeLow : activeLow; }
		
		[[gnu::always_inline]] void Set(bool state = true) override{ cp_port->BSRR = c_pin << ((activeLow ^ state) ? 0 : GPIO_NUMBER); }
		
		bool SetCheck(bool state = true) override
		{
			const bool old = Check();
			if (old == state)
				return false;
			
			cp_port->BSRR = c_pin << ((activeLow ^ state) ? 0 : GPIO_NUMBER);
			return true;
		}
		
		bool ReadFast() const { return cp_port->IDR & c_pin; }
		
		bool CheckFast() const { return cp_port->ODR & c_pin; }
		
		/// Ignores polarity of the pin (active low) and always sets it to logic 1.
		[[gnu::always_inline]] void SetFast() { cp_port->BSRR = c_pin; }
		
		/// Ignores polarity of the pin (active low) and always sets it to logic 0.
		[[gnu::always_inline]] void ResetFast()
		{
			#if GPIO_BRR_BR0 == GPIO_BSRR_BR0
				cp_port->BSRR = c_pin << GPIO_NUMBER;
			#else
				cp_port->BRR = c_pin;
			#endif	// defined(GPIO_BRR_BR0) or defined(GPIO_BRR_BR_0)
		}
		
		[[gnu::always_inline]] void Toggle() override
		{
			const uint32_t odr = cp_port->ODR;
			cp_port->BSRR = ((odr & c_pin) << GPIO_NUMBER) | (~odr & c_pin);	// Simply XORing ODR is not atomic.
		}
		
		/**
		* @param mode - Must be a value of `GPIO_mode` (HAL)
		* @param pull - Must be a value of `GPIO_pull` (HAL)
		* @param speed - Must be a value of `GPIO_speed` (HAL)
		*/
		void SetMode(uint32_t mode, uint32_t pull = GPIO_NOPULL, uint32_t speed = GPIO_SPEED_FREQ_LOW)
		{
			GPIO_InitTypeDef init{ .Pin = c_pin, .Mode = mode, .Pull = pull, .Speed = speed };
			HAL_GPIO_Init(cp_port, &init);
		}
	};
	
	/**
	* Base class for anything representing a collection of @ref _IO "_IO"s.
	* @tparam COUNT The max. number of pins.
	* @tparam T The underlying type for bitmasks.
	*/
	template <size_t COUNT, typename T = uint32_t>
	class _IOs
	{
	public:
		using mask_t = T;
		
		static_assert(is_int_v<mask_t> && std::is_unsigned_v<mask_t>);
		static_assert(COUNT > 1 && COUNT <= sizeof(mask_t) * 8, "Invalid COUNT value!");
		
		static constexpr size_t PIN_COUNT = COUNT;
		static constexpr mask_t ALL_PINS = std::numeric_limits<mask_t>::max();
		
		/// A proxy for a single pin in the collection.
		class PinProxy : public _IO
		{
			friend class _IOs;
			
			const uint8_t c_pin;
			_IOs &m_ios;
			
			PinProxy(_IOs &ios, uint8_t pin_number, bool activeLow) : _IO(activeLow), m_ios(ios), c_pin(pin_number) {}
			
		public:
			bool Read() const override { return activeLow ^ m_ios.ReadBit(c_pin); }
			bool Check() const override { return activeLow ^ m_ios.CheckBit(c_pin); }
			void Set(bool state = true) override { m_ios.SetBit(c_pin, activeLow ^ state); }
			bool SetCheck(bool state = true) override { return m_ios.SetBitCheck(c_pin, activeLow ^ state); }
			void Toggle() override { m_ios.ToggleBit(c_pin); }
		};
		
		virtual ~_IOs() {}
		
		constexpr size_t PinCount() { return COUNT; }
		
		/**
		* @param		active_low		If @c true, inverts the proxy's polarity in addition to the original pin's polarity in the collection
		* (double inversion is possible).
		*/
		PinProxy Proxy(uint8_t pin_number, bool active_low = false) { return PinProxy(*this, pin_number, active_low); }
		
		virtual mask_t Read() const = 0;
		
		[[gnu::always_inline]] virtual bool ReadBit(uint8_t bit_number) const { return (Read() >> bit_number) & mask_t(1u); }
		
		virtual mask_t Check() const = 0;
		
		[[gnu::always_inline]] virtual bool CheckBit(uint8_t bit_number) const { return (Check() >> bit_number) & mask_t(1u); }
		
		/// Sets the state of pins without checking previous states.
		virtual void Set(const mask_t vals = ALL_PINS, const mask_t mask = ALL_PINS) = 0;
		
		/// @retval true if any pin's state was changed.
		virtual mask_t SetCheck(const mask_t vals = ALL_PINS, const mask_t mask = ALL_PINS) = 0;
		
		/// @copydoc _IO::Set
		[[gnu::always_inline]] virtual void SetBit(uint8_t bit_number, bool state = true) { Set(state << bit_number, mask_t(1u) << bit_number); }
		
		/// @copydoc _IO::SetCheck
		[[gnu::always_inline]] virtual bool SetBitCheck(uint8_t bit_number, bool state = true) { return SetCheck(state << bit_number, mask_t(1u) << bit_number); }
		
		/// Has the same effect as @ref Set "Set(0, mask)".
		[[gnu::always_inline]] void Reset(const mask_t mask = ALL_PINS) { Set(mask_t(0), mask); }
		
		/// Has the same effect as @ref SetCheck "SetCheck(0, mask)".
		[[gnu::always_inline]] mask_t ResetCheck(const mask_t mask = ALL_PINS) { return SetCheck(mask_t(0), mask); }
		
		/// Has the same effect as @ref SetBit "SetBit(bit_number, false)".
		[[gnu::always_inline]] virtual void ResetBit(uint8_t bit_number) { Reset(mask_t(1u) << bit_number); }
		
		/// Has the same effect as @ref SetBitCheck "SetBitcheck(bit_number, false)".
		[[gnu::always_inline]] virtual bool ResetBitCheck(uint8_t bit_number) { return ResetCheck(mask_t(1u) << bit_number); }
		
		[[gnu::always_inline]] virtual void Toggle(const mask_t mask = ALL_PINS) { Set(Check() ^ mask, mask); }
		
		[[gnu::always_inline]] virtual void ToggleBit(uint8_t bit_number) { SetBit(bit_number, !CheckBit(bit_number)); }
		
		/**
		* @param mode - Must be a value of `GPIO_mode` (HAL)
		* @param pull - Must be a value of `GPIO_pull` (HAL)
		* @param speed - Must be a value of `GPIO_speed` (HAL)
		*/
		virtual void SetMode(uint32_t mode, uint32_t pull = GPIO_NOPULL, uint32_t speed = GPIO_SPEED_FREQ_LOW, const mask_t mask = ALL_PINS) = 0;
		
		[[gnu::always_inline]] virtual void SetBitMode(uint8_t bit_number, uint32_t mode, uint32_t pull = GPIO_NOPULL, uint32_t speed = GPIO_SPEED_FREQ_LOW)
		{
			SetMode(mode, pull, speed, mask_t(1u) << bit_number);
		}
		
		/**
		* Pulses the pins for the specified time (set/delay/reset).
		* @tparam TIME The underlying type for representing the time.
		* @param time The duration of the pulse.
		* @param vals The type of pulse for each pin (high/low)
		* @param mask The bitmask for @p vals
		* @param delay The delay function to use for @p time
		*/
		template<typename TIME = uint32_t>
		void Pulse(const TIME time, const mask_t vals = ALL_PINS, const mask_t mask = ALL_PINS, Time::DelayFuncPtr<TIME> delay = HAL_Delay)
		{
			static_assert(is_int_v<TIME>);
			
			Set(vals, mask);
			delay(time);
			Set(~vals, mask);
		}
		
		/// @copydoc _IO::Pulse
		/// @param bit_number The index of the pin in the collection.
		template<typename TIME = uint32_t>
		void PulseBit(uint8_t bit_number, const TIME time, bool state = true, STM32T::Time::DelayFuncPtr<TIME> delay = HAL_Delay)
		{
			static_assert(is_int_v<TIME>);
			
			SetBit(bit_number, state);
			delay(time);
			SetBit(bit_number, !state);
		}
		
		template<typename TIME = uint32_t>
		[[deprecated("Use Pulse() instead. Will be removed in v0.7.0.")]]
		void Timed(const TIME time, const uint32_t vals = 0xFFFF'FFFF, Time::DelayFuncPtr<TIME> delay = HAL_Delay, const uint32_t mask = 0xFFFF'FFFF)
		{
			Pulse<TIME>(time, vals, mask, delay);
		}
		
		template<typename TIME = uint32_t>
		[[deprecated("Use PulseBit() instead. Will be removed in v0.7.0.")]]
		void TimedBit(const TIME time, uint8_t bit_number, STM32T::Time::DelayFuncPtr<TIME> delay = HAL_Delay, bool state = true)
		{
			PulseBit<TIME>(bit_number, time, state, delay);
		}
	};
	
	/// Represents an array of @ref IO "IO"s
	template <size_t COUNT, typename T = uint32_t>
	class IOArray : public _IOs<COUNT, T>
	{
		using base = _IOs<COUNT, T>;
		
		std::array<IO, COUNT> m_pins;
		
	public:
		using typename base::mask_t;
		using base::ALL_PINS;
		
		IOArray(std::array<IO, COUNT>&& pins) : m_pins(std::move(pins)) {}
		
		STM32T::IO& operator[](size_t index) { return m_pins[index]; }
		
		mask_t Read() const override
		{
			mask_t bits = mask_t(0);
			for (size_t i = 0; i < COUNT; i++)
				bits |= m_pins[i].Read() << i;
			
			return bits;
		}
		
		[[gnu::always_inline]] bool ReadBit(uint8_t bit_number) const override { return m_pins[bit_number].Read(); }
		
		mask_t Check() const override
		{
			mask_t bits = mask_t(0);
			for (size_t i = 0; i < COUNT; i++)
				bits |= m_pins[i].Check() << i;
			
			return bits;
		}
		
		[[gnu::always_inline]] bool CheckBit(uint8_t bit_number) const override { return m_pins[bit_number].Check(); }
		
		void Set(const mask_t vals = ALL_PINS, const mask_t mask = ALL_PINS) override
		{
			for (size_t i = 0; i < COUNT; i++)
			{
				if (mask & (mask_t(1u) << i))
					m_pins[i].Set((vals >> i) & mask_t(1u));
			}
		}
		
		mask_t SetCheck(const mask_t vals = ALL_PINS, const mask_t mask = ALL_PINS) override
		{
			mask_t changed = mask_t(0);
			
			for (size_t i = 0; i < COUNT; i++)
			{
				if (mask & (mask_t(1u) << i))
					changed |= m_pins[i].SetCheck((vals >> i) & mask_t(1u)) << i;
			}
			
			return changed;
		}
		
		[[gnu::always_inline]] void SetBit(uint8_t bit_number, bool state = true) override { m_pins[bit_number].Set(state); }
		[[gnu::always_inline]] bool SetBitCheck(uint8_t bit_number, bool state = true) override { return m_pins[bit_number].SetCheck(state); }
		
		[[gnu::always_inline]] void ResetBit(uint8_t bit_number) override { m_pins[bit_number].Reset(); }
		[[gnu::always_inline]] bool ResetBitCheck(uint8_t bit_number) override { return m_pins[bit_number].ResetCheck(); }
		
		void Toggle(const mask_t mask = ALL_PINS) override
		{
			for (size_t i = 0; i < COUNT; i++)
			{
				if (mask & (mask_t(1u) << i))
					m_pins[i].Toggle();
			}
		}
		
		[[gnu::always_inline]] void ToggleBit(uint8_t bit_number) override { m_pins[bit_number].Toggle(); }
		
		void SetMode(uint32_t mode, uint32_t pull = GPIO_NOPULL, uint32_t speed = GPIO_SPEED_FREQ_LOW, const mask_t mask = ALL_PINS) override
		{
			for (size_t i = 0; i < COUNT; i++)
			{
				if (mask & (mask_t(1u) << i))
					m_pins[i].SetMode(mode, pull, speed);
			}
		}
		
		[[gnu::always_inline]] void SetBitMode(uint8_t bit_number, uint32_t mode, uint32_t pull = GPIO_NOPULL, uint32_t speed = GPIO_SPEED_FREQ_LOW) override
		{
			m_pins[bit_number].SetMode(mode, pull, speed);
		}
	};
	
	struct ScopeIO
	{
		IO m_io;
		
		ScopeIO(IO io) : m_io(io) { m_io.Set(); }
		~ScopeIO() { m_io.Reset(); }
	};
	
	/// For passive buzzers
	class PassiveBuzzer : public IO
	{
		using base = IO;
		
	public:
		using base::base;
		
		/// @param	tunes	A list of pairs of {time (ms), frequency (Hz)}
		void Play(std::initializer_list<std::pair<uint16_t, uint16_t>> tunes)
		{
			for (auto tune : tunes)
				Tone(tune.first, tune.second);
		}
		
		// Outcomes
		void Success() { Play({ {60, 2000}, {40, 0}, {100, 2700} }); }
		void TaskComplete() { Play({ {80, 2700}, {80, 0}, {250, 2700} }); }
		void Error() { Play({ {120, 2000}, {80, 0}, {300, 2000} }); }
		void Failure() { Play({ {600, 1600} }); }						// No retry
		void Timeout() { Play({ {100, 2400}, {100, 0}, {100, 2400}, {100, 0}, {300, 2000} }); }
		void Duplicate() { Play({ {50, 2400}, {50, 0}, {50, 2400} }); }
		void NotFound() { Play({ {60, 2400}, {40, 0}, {200, 2000} }); }
		void InvalidInput() { Play({ {150, 2000} }); }
		void AccessDenied() { Play({ {100, 2000}, {60, 0}, {100, 2000}, {60, 0}, {100, 2000} }); }
		
		// Interaction
		void KeyClick() { Play({ {8, 2700} }); }
		void Acknowledge() { Play({ {40, 2700} }); }
		void ConfirmNeeded() { Play({ {100, 2400}, {60, 0}, {100, 2700}, {300, 0}, {100, 2400}, {60, 0}, {100, 2700} }); }
		void Cancel() { Play({ {60, 2400}, {40, 0}, {60, 2000} }); }
		void Busy() { Play({ {250, 2000}, {250, 0}, {250, 2000} }); }
		void Notification() { Play({ {80, 2700}, {40, 0}, {80, 2400} }); }
		
		// System
		void Startup() { Play({ {80, 2000}, {40, 0}, {80, 2400}, {40, 0}, {160, 2700} }); }
		void Shutdown() { Play({ {80, 2700}, {40, 0}, {80, 2400}, {40, 0}, {160, 2000} }); }
		void Ready() { Play({ {200, 2700} }); }
		void Connected() { Play({ {40, 2400}, {20, 0}, {40, 2700} }); }
		void Disconnected() { Play({ {40, 2700}, {20, 0}, {40, 2400} }); }
		void Warning() { Play({ {400, 2400}, {200, 0}, {400, 2400} }); }
		void CriticalAlarm() { Play({ {150, 2700}, {100, 0}, {150, 2700}, {100, 0}, {150, 2700}, {600, 0} }); }
		void LowBattery() { Play({ {60, 2000}, {500, 0}, {60, 2000} }); }
	};
	
	/// For active buzzers
	class ActiveBuzzer : public IO
	{
		using base = IO;
		
	public:
		using base::base;
		
		void Play(std::initializer_list<std::pair<uint16_t, bool>> tunes)
		{
			for (auto tune : tunes)
			{
				if (tune.second)
					Pulse(tune.first, 1);
				else
					HAL_Delay(tune.first);
			}
		}
		
		void KeyClick() { Play({ {20, 1} }); }
		void Acknowledge() { Play({ {40, 1} }); }
		void Ready() { Play({ {150, 1} }); }
		void Shutdown() { Play({ {400, 1} }); }
		void Failure() { Play({ {800, 1} }); }	// No retry
		
		void Success() { Play({ {60, 1}, {60, 0}, {60, 1} }); }
		void TaskComplete() { Play({ {60, 1}, {80, 0}, {250, 1} }); }
		void Error() { Play({ {250, 1}, {100, 0}, {250, 1} }); }
		void NotFound() { Play({ {250, 1}, {80, 0}, {60, 1} }); }
		void AccessDenied() { Play({ {80, 1}, {60, 0}, {80, 1}, {60, 0}, {300, 1} }); }
		void Duplicate() { Play({ {40, 1}, {40, 0}, {40, 1}, {40, 0}, {40, 1} }); }
		void Timeout() { Play({ {100, 1}, {300, 0}, {100, 1}, {300, 0}, {100, 1} }); }
		void ConfirmNeeded() { Play({ {60, 1}, {60, 0}, {60, 1}, {300, 0}, {60, 1}, {60, 0}, {60, 1} }); }
		void Warning() { Play({ {400, 1}, {200, 0}, {400, 1} }); }
		void CriticalAlarm() { Play({ {150, 1}, {100, 0}, {150, 1}, {100, 0}, {150, 1}, {600, 0} }); }
		void LowBattery() { Play({ {60, 1}, {500, 0}, {60, 1} }); }
		
		// Shared patterns (too similar in meaning to deserve their own rhythm)
		void InvalidInput() { Error(); }
		void Cancel() { Acknowledge(); }
		void Notification() { Ready(); }
		void Busy() { Timeout(); }
		void Startup() { TaskComplete(); }
		void Connected() { Success(); }
		void Disconnected() { Timeout(); }
	};
}

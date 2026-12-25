/// @file

#pragma once

#include "../Core/Adapters.hpp"
#include "../IO.hpp"
#include "../Core/strv.hpp"

#include <numeric>	// std::accumulate
#include <cassert>
#include <bit>		// byteswap
#include <span>



namespace STM32T
{
	#if defined(HAL_UART_MODULE_ENABLED) or defined(__DOXYGEN__)
	/**
	* Usefull for using the HLK-FPM383C fingerprint module. Automatically inserts a delay between commands so you can call methods back to back.
	* @attention Some commands have been observed to work with the wrong password.
	* The module also returns the correct password in the response for a wrong password :|
	* \n I assume this can be disabled by setting a bit in the (poorly documented) system policy.
	*/
	class FPM383C
	{
	public:
		static constexpr uint8_t DEFAULT_ENROLLMENTS = 6, MAX_ENROLLMENTS = 16;		///< The maximum number of images (stiches) for a single fingerprint.
		static constexpr uint32_t
			DEFAULT_TIMEOUT		= 200,		///< The default timeout for getting a response.
			AUTO_ENROLL_TIMEOUT	= 15'000,
			MATCH_SYNC_TIMEOUT	= 10'000;
		
		enum class Status : uint8_t
		{
			Ok,					///< No error
			IllegalCommand,		///< Command not recognized
			IllegalLength,		///< Incorrect frame length
			IllegalData,		///< Invalid parameter sent
			Busy,				///< Module busy
			NoRequest,			///< Result queried with no request
			SWError,			///< Software error (module)
			HWError,
			NoFinger,			///< Finger was not detected in time
			FingerError, NoMatch, StorageFull, StorageWError, StorageRError,
			LowQuality,			///< Low quality image
			Duplicate,			///< Fingerprint already exists
			AreaSmall,			///< Fingerprint area is small, press harder
			MoveLarge,			///< Finger moved too much
			MoveSmall,			///< Finger didn't move enough
			IdFull,
			ImageCaptureError,
			Interrupt, NoUpdate, IllegalID, GainError, Overflow, Sleep,
			WrongPass,			///< Defeats the purpose of the password 🤦‍♂️
			Checksum ,			///< Checksum error
			FlashWError = 0x22,
			
			Invalid = 0xFB,		///< Invalid argument provided
			Timeout,			///< Reception timeout
			UARTError,			///< UART error
			ResponseError,		///< Error in the response
			Unknown				///< Unknown error
		};
		
		static constexpr strv StatusName(const Status status)
		{
			switch (status)
			{
				case Status::Ok:				return "Ok"sv;
				case Status::IllegalCommand:	return "IllegalCommand"sv;
				case Status::IllegalLength:		return "IllegalLength"sv;
				case Status::IllegalData:		return "IllegalData"sv;
				case Status::Busy:				return "Busy"sv;
				case Status::NoRequest:			return "NoRequest"sv;
				
				case Status::NoFinger:			return "NoFinger"sv;
				
				case Status::LowQuality:		return "LowQuality"sv;
				case Status::Duplicate:			return "Duplicate"sv;
				case Status::AreaSmall:			return "AreaSmall"sv;
				case Status::MoveLarge:			return "MoveLarge"sv;
				case Status::MoveSmall:			return "MoveSmall"sv;
				case Status::WrongPass:			return "WrongPass"sv;
				case Status::Checksum:			return "Checksum"sv;
				
				case Status::Invalid:			return "Invalid"sv;
				case Status::Timeout:			return "Timeout"sv;
				case Status::UARTError:			return "UARTError"sv;
				case Status::ResponseError:		return "ResponseError"sv;
				case Status::Unknown:			return "Unknown"sv;
				
				default:						return "???"sv;
			}
		}
		
		enum class LEDMode : uint8_t
		{
			Off,	///< Permanently off
			On,		///< Permanently on
			Auto,	///< Turns on when touched
			
			PWM,	///< PWM (Breathing) mode
			Breathe = PWM,
			
			Flash,	///< Flashing mode
			Blink = Flash
		};
		
		enum class LEDColor : uint8_t { None, G, R, RG, B, RB, GB, RGB };
		
		enum class ClearMode : uint8_t
		{
			Single,		///< Clear one fingerprint
			All,		///< Clear all fingerprints
			Multi,		///< Clear multiple fingerprints
			Range		///< Clear a range of fingerprints
		};
		
	private:
		static constexpr uint8_t
			HEADER[8] = { 0xF1, 0x1F, 0xE2, 0x2E, 0xB6, 0x6B, 0xA8, 0x8A },
			HEADER_SUM = uint8_t(HEADER[0] + HEADER[1] + HEADER[2] + HEADER[3] + HEADER[4] + HEADER[5] + HEADER[6] + HEADER[7]);
		
		struct Cmd
		{
			friend class STM32T::FPM383C;
			
			static constexpr uint8_t N = 0xFF;
			
			uint8_t type, subType, sendLen, recvLen;
			
		private:
			constexpr Cmd ModifySend(uint8_t send) const { return {type, subType, send, recvLen}; }
			constexpr Cmd ModifyRecv(uint8_t recv) const { return {type, subType, sendLen, recv}; }
		};
		
		/**
		* @param sender		Send the data and returns the checksum of the data (simple byte sum).
		*/
		void Send(const Cmd cmd, const std::function<uint8_t()> &sender)
		{
			uint8_t header[3 + 6];
			unpack_be<uint16_t>(header, 7u + cmd.sendLen);
			header[2] = ~(HEADER_SUM + header[0] + header[1]) + 1;
			
			unpack_be<uint32_t>(header + 3, m_password);
			header[7] = cmd.type;
			header[8] = cmd.subType;
			
			Time::WaitAfter_Tick(m_lastSend, m_sendDelay);
			p_uart->SendAsync(HEADER, sizeof(HEADER));
			p_uart->SendAsync(header, sizeof(header));
			
			uint8_t checksum = std::accumulate(header + 3, std::end(header), 0_u8);
			
			if (cmd.sendLen && sender)
				checksum += sender();
			
			checksum = ~checksum + 1;
			p_uart->Send(&checksum, 1);
			
			m_lastSend = HAL_GetTick();
		}
		
		void Send(const Cmd cmd, uint8_t *data, bool reverse)
		{
			return Send(cmd, [this, len = cmd.sendLen, data, reverse]() -> uint8_t
			{
				if (!len || !data)
					return 0;
				
				if (reverse)
					std::reverse(data, data + len);
				
				p_uart->SendAsync(data, len);
				return std::accumulate(data, data + len, 0_u8);
			});
		}
		
		/**
		* @param cmd		The expected command information
		* @param receiver	Receives the data and returns the status and the checksum of the data (simple byte sum). Must also receive the final checksum.
		* The inputs are: the checksum of the data so far, remaining time to receive.
		* The outputs are: UART status, final checksum (will be ignored if status isn't OK).
		* @param timeout	Timeout in milliseconds
		*/
		Status Receive(const Cmd cmd, const std::function<std::pair<Adapter::Status, uint8_t> (uint8_t, uint32_t)> &receiver, const uint32_t timeout)
		{
			if (!receiver)
				return Status::Invalid;
			
			uint8_t header[sizeof(HEADER) + 3 + 10];
			
			const uint32_t start = HAL_GetTick();
			
			p_uart->PrepareReceive();
			
			using US = Adapter::Status;
			US stat = p_uart->Receive(header, sizeof(header), timeout);
			
			if (stat == US::Ok)
			{
				const uint16_t len = pack_be<uint16_t>(header + sizeof(HEADER)) - 11;
				const uint8_t type = header[sizeof(HEADER) + 3 + 4], subType = header[sizeof(HEADER) + 3 + 4 + 1];
				
				if (std::memcmp(header, HEADER, sizeof(HEADER)) != 0
					|| std::accumulate(header + sizeof(HEADER), header + sizeof(HEADER) + 3, HEADER_SUM) != 0
					|| len > cmd.recvLen || type != cmd.type || subType != cmd.subType)
					return Status::ResponseError;
				
				uint8_t checksum = std::accumulate(header + sizeof(HEADER) + 3, std::end(header), 0_u8);
				if (len == 0)	// Status only
				{
					uint8_t _c;
					stat = p_uart->Receive(&_c, 1, Time::Remaining_Tick(start, timeout));
					checksum += _c;
				}
				else
				{
					const auto [_s, _c] =
						receiver(checksum, Time::Remaining_Tick(start, timeout));
					
					stat = _s;
					checksum = _c;
				}
				
				if (stat == US::Ok)
				{
					if (checksum != 0)
						return Status::ResponseError;
					
					const uint32_t
						password = pack_be<uint32_t>(header + sizeof(HEADER) + 3),
						error = pack_be<uint32_t>(header + sizeof(HEADER) + 3 + 6);
					
					if (error <= uint32_t(Status::Checksum)
						|| error == uint32_t(Status::FlashWError)
						|| error == uint32_t(Status::Unknown))
						return Status(error);
					
					return Status::ResponseError;
				}
			}
			
			switch (stat)
			{
				case US::Timeout:	return Status::Timeout;
				case US::Error:
				case US::Busy:		return Status::UARTError;
				default:			return Status::Unknown;
			}
		}
		
		/**
		* @param cmd		The expected command information
		* @param data		Must be at least @p cmd.recvLen bytes long.
		* @param reverse	Whether the data should be reversed (byte swap).
		* @param timeout	Timeout in milliseconds
		*/
		Status Receive(const Cmd cmd, uint8_t *data, bool reverse, const uint32_t timeout)
		{
			if (cmd.recvLen && !data)
				return Status::Invalid;
			
			return Receive(cmd, [this, data, reverse, len = cmd.recvLen](uint8_t checksum, uint32_t timeout) -> std::pair<Adapter::Status, uint8_t>
			{
				using US = Adapter::Status;
				US stat;
				const uint32_t start = HAL_GetTick();
				
				if (len && data)
				{
					stat = p_uart->Receive(data, len, timeout);
					if (stat != US::Ok)
						return {stat, 0};
				}
				
				uint8_t _c;
				stat = p_uart->Receive(&_c, 1, Time::Remaining_Tick(start, timeout));
				checksum += _c;
				
				if (stat == US::Ok && len)
				{
					checksum = std::accumulate(data, data + len, checksum);
					if (reverse && checksum == 0)
						std::reverse(data, data + len);
				}
				
				return {stat, checksum};
			}, timeout);
		}
		
		Status Command(const Cmd cmd, const std::function<uint8_t()> &sender,
			const std::function<std::pair<Adapter::Status, uint8_t> (uint8_t, uint32_t)> &receiver, const uint32_t timeout = DEFAULT_TIMEOUT)
		{
			Send(cmd, sender);
			return Receive(cmd, receiver, timeout);
		}
		
		/**
		* @param sender		Send the data and returns the checksum of the data (simple byte sum).
		*/
		Status Command(const Cmd cmd, const std::function<uint8_t()> &sender, void *recv = nullptr, bool reverseRecv = false,
			const uint32_t timeout = DEFAULT_TIMEOUT)
		{
			Send(cmd, sender);
			return Receive(cmd, reinterpret_cast<uint8_t *>(recv), reverseRecv, timeout);
		}
		
		Status Command(const Cmd cmd, void *send, bool reverseSend,
			const std::function<std::pair<Adapter::Status, uint8_t> (uint8_t, uint32_t)> &receiver, const uint32_t timeout = DEFAULT_TIMEOUT)
		{
			Send(cmd, reinterpret_cast<uint8_t *>(send), reverseSend);
			return Receive(cmd, receiver, timeout);
		}
		
		Status Command(const Cmd cmd, void *send = nullptr, bool reverseSend = false, void *recv = nullptr, bool reverseRecv = false,
			const uint32_t timeout = DEFAULT_TIMEOUT)
		{
			Send(cmd, reinterpret_cast<uint8_t *>(send), reverseSend);
			return Receive(cmd, reinterpret_cast<uint8_t *>(recv), reverseRecv, timeout);
		}
		
		Status _Match(const Cmd cmd, uint16_t *result, uint16_t *score, uint16_t *id, const uint32_t timeout)
		{
			uint8_t buf[6];
			const Status stat = Command(cmd, nullptr, false, buf, false, timeout);
			
			*result = pack_be<uint16_t>(buf);
			*score = pack_be<uint16_t>(buf + 2);
			*id = pack_be<uint16_t>(buf + 4);
			
			return stat;
		}
		
		Status _Clear(const Cmd cmd, ClearMode mode, std::span<const uint16_t> ids, const uint32_t timeout)
		{
			switch (mode)
			{
				case ClearMode::Single: if (ids.size() < 1) return Status::Invalid;
				case ClearMode::All:
				{
					uint8_t buf[3] = { uint8_t(mode) };
					unpack_be<uint16_t>(buf + 1, mode == ClearMode::All ? 0u : ids[0]);
					
					return Command(cmd.ModifySend(sizeof(buf)), buf, false, nullptr, false, timeout);
				}
				
				case ClearMode::Multi:
				{
					if (ids.size() < 2)
						return Status::Invalid;
					
					return Command(cmd.ModifySend(1 + 2 + ids.size() * 2), [this, ids]() -> uint8_t
					{
						uint8_t checksum = uint8_t(ClearMode::Multi);
						p_uart->SendAsync(&checksum, sizeof(checksum));
						
						uint8_t buf[2];
						
						unpack_be<uint16_t>(buf, ids.size());
						p_uart->Send(buf, sizeof(buf));
						checksum += buf[0] + buf[1];
						
						for (const auto id : ids)
						{
							unpack_be<uint16_t>(buf, id);
							p_uart->Send(buf, sizeof(buf));		// Because the buffer is reused
							checksum += buf[0] + buf[1];
						}
						
						return checksum;
					}, nullptr, false, timeout);
				}
				
				case ClearMode::Range:
				{
					if (ids.size() < 2)
						return Status::Invalid;
					
					return Command(cmd.ModifySend(1 + 4), [this, ids]() -> uint8_t
					{
						uint8_t buf[5] = { uint8_t(ClearMode::Range) };
						
						const auto [l, h] = std::minmax(ids[0], ids[1]);
						unpack_be<uint16_t>(buf + 1, l);
						unpack_be<uint16_t>(buf + 3, h);
						
						const uint8_t checksum = std::accumulate(std::begin(buf), std::end(buf), 0_u8);
						p_uart->Send(buf, sizeof(buf));
						
						return checksum;
					}, nullptr, false, timeout);
				}
				
				default: return Status::Invalid;
			}
		}
		
		Adapter::UART *const p_uart;
		uint32_t m_password;
		const uint32_t m_sendDelay;
		uint32_t m_lastSend = 0;
		uint8_t m_maxEnrollments = DEFAULT_ENROLLMENTS;
		
	public:
		class Finger
		{
			friend class FPM383C;
			
			static constexpr Cmd
				Enrollment			{ 0x01, 0x11, 1, 0 },	// 1
				Query_Enrollment	{ 0x01, 0x12, 0, 3 },	// 2
				Save				{ 0x01, 0x13, 2, 0 },	// 3
				Query_Save			{ 0x01, 0x14, 0, 2 },	// 4
				Update				{ 0x01, 0x16, 2, 0 },	// 6
				Auto_Enroll			{ 0x01, 0x18, 4, 4 },	// 8
				Query_Match			{ 0x01, 0x22, 0, 6 },	// 10
				Match_Sync			{ 0x01, 0x23, 0, 6 },	// 11
				Clear				{ 0x01, 0x31, Cmd::N, 0 },	// 12
				Query_Exist			{ 0x01, 0x33, 2, 3 },	// 14
				Query_Dist			{ 0x01, 0x34, 0, 66 },	// 15
				Query_Presence		{ 0x01, 0x35, 0, 1 },	// 16
				Clear_Sync			{ 0x01, 0x36, Cmd::N, 0 },	// 17
				Query_Confirm		{ 0x01, 0x42, 0, 6 },	// 19
				Download_Info		{ 0x01, 0x51, 4, 0 },	// 20
				Download_Data		{ 0x01, 0x52, Cmd::N, 0 },	// 21
				Upload_Info			{ 0x01, 0x53, 2, 2 },	// 22
				Upload_Data			{ 0x01, 0x54, 2, 130 };	// 23
			
		public:
			static constexpr Cmd
				Cancel_Enroll_Match	{ 0x01, 0x15, 0, 0 },	// 5
				Query_Update		{ 0x01, 0x17, 0, 0 },	// 7
				Match				{ 0x01, 0x21, 0, 0 },	// 9
				Query_Clear			{ 0x01, 0x32, 0, 0 },	// 13
				Confirm				{ 0x01, 0x41, 0, 0 };	// 18
		};
		
		class System
		{
			friend class FPM383C;
			
			static constexpr Cmd
				Set_Pass			{ 0x02, 0x01, 4, 0 },	// 24
				Get_Count			{ 0x02, 0x03, 0, 2 },	// 26
				Get_Gain			{ 0x02, 0x09, 0, 3 },	// 27
				Get_Threshold		{ 0x02, 0x0B, 0, 2 },	// 28
				Sleep				{ 0x02, 0x0C, 1, 0 },	// 29
				Set_Enrollments		{ 0x02, 0x0D, 1, 0 },	// 30
				Set_LED				{ 0x02, 0x0F, 5, 0 },	// 31
				Get_Policy			{ 0x02, 0xFB, 0, 4 },	// 32
				Set_Policy			{ 0x02, 0xFC, 4, 0 };	// 33
			
		public:
			static constexpr Cmd
				Reset				{ 0x02, 0x02, 0, 0 };	// 25
		};
		
		class Maint
		{
			friend class FPM383C;
			
			static constexpr Cmd
				Read_ID				{ 0x03, 0x01, 0, 16 },	// 34
				Set_Baud			{ 0x03, 0x04, 4, 0 },	// 36
				Set_Pass2			{ 0x03, 0x05, 4, 0 };	// 37
			
		public:
			static constexpr Cmd
				Heartbeat			{ 0x03, 0x03, 0, 0 };	// 35
		};
		
		/**
		* @param huart		The UART handle to use
		* @param useIT		Whether or not the global interrupt is enabled for @p huart
		* @param sendDelay	The minimum time between sending commands - can be 0.
		* @remark Call Init() before using other methods.
		*/
		FPM383C(Adapter::UART *uart, uint32_t password = 0, uint32_t sendDelay = 100)
			: p_uart(uart), m_password(password), m_sendDelay(sendDelay) {}
		
		/**
		* @remark Call this at startup or after resetting the module.
		* @param	startTick		The time of startup/reset returned by @c HAL_GetTick(). 0 can be used for startup.
		*/
		void Init(const uint32_t startTick)
		{
			using US = Adapter::Status;
			
			uint8_t ch;
			const auto stat = p_uart->Receive(&ch, 1, 200);
			if ((stat == US::Ok && ch == 0x55) || stat == US::Timeout)
				return;
			
			Time::WaitAfter_Tick(startTick, 200);
		}
		
		/**
		* Only for public commands in Finger, System, and Maint.
		* 5.5, 5.7, 5.9, 5.13, 5.18, 5.25, 5.35
		*/
		Status Simple(const Cmd cmd, const uint32_t timeout = DEFAULT_TIMEOUT)
		{
			assert(cmd.sendLen == 0 && cmd.recvLen == 0);
			return Command(cmd, nullptr, false, nullptr, false, timeout);
		}
		
		/**
		* @brief 5.1: Start a new fingerprint enrollment
		* 
		* @see SetEnrollments
		*/
		Status StartEnrollment(uint8_t index)
		{
			if (index < 1 || index > m_maxEnrollments)
				return Status::Invalid;
			
			return Command(Finger::Enrollment, &index);
		}
		
		/**
		* @brief 5.2: Get the result of the last enrollment
		* 
		* @remark Parameters are not modified in case of error.
		*/
		Status QueryEnrollment(uint16_t *id, uint8_t *progress)
		{
			struct { uint16_t id; uint8_t prog; } res;
			
			const auto stat = Command(Finger::Query_Enrollment, nullptr, false, &res);
			if (stat == Status::Ok)
			{
				*id = std::byteswap(res.id);
				*progress = res.prog;
			}
			
			return stat;
		}
		
		/// @brief 5.3: Save the enrolled fingerprint
		Status SaveFinger(uint16_t id) { return Command(Finger::Save, &id, true); }
		
		/// @brief 5.4: Get the result of fingerprint saving
		Status QuerySave(uint16_t *id) { return Command(Finger::Query_Save, nullptr, false, id, true); }
		
		/// @brief 5.5: Cancel Fingerprint Enrollment or Matching
		Status Cancel() { return Simple(Finger::Cancel_Enroll_Match); }
		
		/// @brief 5.6: Update stored fingerprint (self-learning)
		Status UpdateFinger(uint16_t id) { return Command(Finger::Update, &id, true); }
		
		/// @brief 5.7:  Query Feature Update Result
		Status QueryUpdate() { return Simple(Finger::Query_Update); }
		
		/**
		* @brief 5.8: Auto enrollment
		* @param[in]	lift					If true, the finger must be lifted after every press.
		* @param[inout]	numPresses				Specifies the number of requested presses and returns the actual number of presses.
		* @param[inout]	id						Specifies the requested ID and returns the allocated ID.
		* @param[out]	progress(optional)		Returns the progress of enrollment (max. 100).
		* @note Overwrites the specified ID if it exists. 0xFFFF means an ID will be chosen automatically.
		* @warning Blocks up to AUTO_ENROLL_TIMEOUT milliseconds after the finger is lifted or if no finger is pressed. Needs to be canceled if it times out.
		* @todo Add checker function for each response
		*/
		Status AutoEnroll(bool lift, uint8_t *numPresses, uint16_t *id, uint8_t *progress = nullptr)
		{
			if (*numPresses < 1 || *numPresses > m_maxEnrollments)
				return Status::Invalid;
			
			uint8_t buf[4] = { lift, *numPresses };
			unpack_be<uint16_t>(buf + 2, *id);
			
			Send(Finger::Auto_Enroll, buf, false);
			
			Status stat = Status::Ok;
			uint8_t p = *numPresses + 1;
			
			do
			{
				stat = Receive(Finger::Auto_Enroll, buf, false, AUTO_ENROLL_TIMEOUT);	// According to manual should be 10s but it responds after ~15s.
				if (buf[0] != 0xFF)
					*numPresses = buf[0];
				else
					break;
				
				if (stat == Status::Ok)
					--p;
			}
			while ((stat == Status::Ok || stat == Status::AreaSmall || stat == Status::MoveLarge || stat == Status::MoveSmall) && p);
			
			*id = pack_be<uint16_t>(buf + 1);
			
			if (progress)
				*progress = buf[3];
			
			return stat;
		}
		
		/// @brief 5.9: Match fingerprint
		Status Match() { return Simple(Finger::Match); }
		
		/**
		* @brief 5.10: Query matching result
		* @param[out]	result		Not specified in the manual.
		* @param[out]	score		Not specified in the manual (seems to be [0, 9999]).
		* @param[out]	id			The ID of the matched fingerprint
		*/
		Status QueryMatch(uint16_t *result, uint16_t *score, uint16_t *id) { return _Match(Finger::Query_Match, result, score, id, DEFAULT_TIMEOUT); }
		
		/**
		* @brief 5.11: Query matching result (synchronous)
		* @copydetails QueryMatch
		* @warning Blocks for up to MATCH_SYNC_TIMEOUT milliseconds.
		*/
		Status MatchSync(uint16_t *result, uint16_t *score, uint16_t *id) { return _Match(Finger::Match_Sync, result, score, id, MATCH_SYNC_TIMEOUT); }
		
		/**
		* @brief 5.12: Remove fingerprint(s)
		* 
		* @param mode		The mode of clearing
		* @param ids		The ID or IDs to be deleted. Based on the @p mode:
		* \n ClearMode::Single:		Must have at least one ID. The first one will be used.
		* \n ClearMode::All:		Won't be used.
		* \n ClearMode::Multi:		Must have at least two ID.
		* \n ClearMode::Range:		Must have at least two IDs. The first two will be used.
		*/
		Status ClearFinger(ClearMode mode, std::span<const uint16_t> ids = {}) { return _Clear(Finger::Clear, mode, ids, DEFAULT_TIMEOUT); }
		
		/**
		* @brief 5.14: Qurey fingerprint existence
		*/
		Status IsFingerprint(uint16_t id, bool *exist)
		{
			uint8_t buf[3];
			const Status stat = Command(Finger::Query_Exist, &id, true, buf);
			
			if (stat == Status::Ok && pack_le<uint16_t>(buf + 1) != id)		// little-endian because id has already been flipped.
				return Status::ResponseError;
			
			*exist = buf[0];
			return stat;
		}
		
		/**
		* @brief 5.15: Get fingerprint storage distribution
		* @param[out]	count		The total number of stored fingerprints (or maximum possible number?)
		* @param[out]	info		Must be at least 64 bytes long.
		*/
		Status GetDistribution(uint16_t *count, uint8_t *info)
		{
			return Command(Finger::Query_Dist, nullptr, false,
				[this, count, info](uint8_t checksum, uint32_t timeout) -> std::pair<Adapter::Status, uint8_t>
			{
				using US = Adapter::Status;
				
				US stat;
				const uint32_t start = HAL_GetTick();
				
				uint8_t *const count_buf = reinterpret_cast<uint8_t *>(count);
				stat = p_uart->Receive(count_buf, 2, timeout);
				
				if (stat == US::Ok)
				{
					stat = p_uart->Receive(info, 64, Time::Remaining_Tick(start, timeout));
					if (stat == US::Ok)
					{
						uint8_t _c;
						stat = p_uart->Receive(&_c, 1, Time::Remaining_Tick(start, timeout));
						checksum += _c;
						
						if (stat == US::Ok)
						{
							checksum = std::accumulate(info, info + 64, checksum) + count_buf[0] + count_buf[1];
							if (checksum == 0)
								*count = std::byteswap(*count);
						}
					}
				}
				
				return {stat, checksum};
			});
		}
		
		/**
		* @brief 5.16: Check whether a finger is present on the module
		* 
		* @param[out] present		Set to @c false if finger is not present, @c true otherwise. Not modified if there is an error.
		*/
		Status IsFingerPresent(bool *present)
		{
			uint8_t val;
			const auto stat = Command(Finger::Query_Presence, nullptr, false, &val);
			
			if (stat == Status::Ok)
				*present = val;
			
			return stat;
		}
		
		/**
		* Waits until the finger presence state is @p state or an error occurs.
		* 
		* @param[in] state			The desired state
		* @param[in] ignoreErrors	If @c true, keeps checking even if there is an error.
		* @return The last status
		*/
		Status WaitForFinger(bool state, bool ignoreErrors = false, uint32_t timeout = 10'000)
		{
			bool pressed;
			Status stat;
			const uint32_t start = HAL_GetTick();
			
			do
			{
				stat = IsFingerPresent(&pressed);
				if (!ignoreErrors && stat != Status::Ok)
					return stat;
			}
			while (pressed != state && HAL_GetTick() - start < timeout);	// Should be <= but another query takes much longer than 1ms.
			
			return stat;
		}
		
		/**
		* @brief 5.17: Remove fingerprint(s) (synchronous)
		* @copydetails ClearFinger
		* @warning Blocks for up to 1s.
		*/
		Status ClearFingerSync(ClearMode mode, std::span<const uint16_t> ids = {}) { return _Clear(Finger::Clear_Sync, mode, ids, 1000); }
		
		/**
		* @brief 5.19: Query enrolled fingerprint confirmation result
		* @copydetails QueryMatch
		*/
		Status QueryConfirm(uint16_t *result, uint16_t *score, uint16_t *id) { return _Match(Finger::Query_Confirm, result, score, id, DEFAULT_TIMEOUT); }
		
		/**
		* @brief 5.20: Fingerprint feature information download
		* @param	id		The ID of the fingerprint to download
		* @param	len		The length of the fingerprint data (max. 8192)
		*/
		Status DownloadInfo(uint16_t id, uint16_t len)
		{
			if (len > 8192)
				return Status::Invalid;
			
			uint8_t buf[4];
			unpack_be<uint16_t>(buf, id);
			unpack_be<uint16_t>(buf + 2, len);
			
			return Command(Finger::Download_Info, buf);
		}
		
		/**
		* @brief 5.21: Fingerprint feature data download
		* @param	data	The fingerprint data frame to download
		* @param	len		The length of the fingerprint data frame (max. 128)
		* @param	frame	The number of data frame
		*/
		Status DownloadData(const uint8_t *data, uint16_t len, uint16_t frame)
		{
			if (len > 128)
				return Status::Invalid;
			
			return Command(Finger::Download_Data.ModifySend(len + 2), [this, data, len, frame]() -> uint8_t
			{
				uint8_t f_buf[2];
				unpack_be<uint16_t>(f_buf, frame);
				p_uart->SendAsync(f_buf, 2);
				
				const uint8_t checksum = f_buf[0] + f_buf[1];
				
				p_uart->SendAsync(data, len);
				return std::accumulate(data, data + len, checksum);
			});
		}
		
		/**
		* @brief 5.21: Fingerprint feature data download
		* @param	data	The fingerprint data to download
		* @param	len		The length of the fingerprint data (max. 8192)
		*/
		Status DownloadData(const uint8_t *data, uint16_t len)
		{
			if (len > 8192)
				return Status::Invalid;
			
			uint16_t frame = 0;
			
			for (; len > 128; len -= 128, data += 128, ++frame)
			{
				Status stat = DownloadData(data, 128, frame);
				if (stat != Status::Ok)		// todo: test this
					return stat;
			}
			
			return DownloadData(data, len, frame);
		}
		
		/**
		* @brief 5.22: Fingerprint feature information upload
		* @param[inout]		id_len		The ID of the fingerprint. Returns the length of the data
		*/
		Status UploadInfo(uint16_t *id_len) { return Command(Finger::Upload_Info, id_len, true, id_len, true); }
		
		/**
		* @brief 5.23: Fingerprint feature data upload
		* @param	num		The frame number
		* @param	data	Must be at least 128 bytes long (even for the last frame)
		*/
		Status UploadData(uint16_t num, uint8_t *data)
		{
			auto receiver = [this, &num, data](uint8_t checksum, uint32_t timeout) -> std::pair<Adapter::Status, uint8_t>
			{
				using US = Adapter::Status;
				
				US stat;
				const uint32_t start = HAL_GetTick();
				
				uint8_t num_buf[2];
				stat = p_uart->Receive(num_buf, 2, timeout);
				num = pack_be<uint16_t>(num_buf);
				
				if (stat == US::Ok)
				{
					stat = p_uart->Receive(data, 128, Time::Remaining_Tick(start, timeout));
					if (stat == US::Ok)
					{
						uint8_t _c;
						stat = p_uart->Receive(&_c, 1, Time::Remaining_Tick(start, timeout));
						checksum += _c;
						
						if (stat == US::Ok)
							checksum = std::accumulate(data, data + 128, checksum) + num_buf[0] + num_buf[1];
					}
				}
				
				return {stat, checksum};
			};
			
			const uint16_t num_orig = num;
			
			const auto stat = Command(Finger::Upload_Data, &num, true, receiver);
			return stat == Status::Ok ? (num == num_orig ? stat : Status::ResponseError) : stat;	// todo: test this
		}
		
		/**
		* @brief 5.24: Set password (temporary)
		*/
		Status SetPass(uint32_t pass)
		{
			const auto stat = Command(System::Set_Pass, &pass, true);
			if (stat == Status::Ok)
				m_password = std::byteswap(pass);
			
			return stat;
		}
		
		/// @brief 5.25: Reset module
		Status Reset() { return Simple(System::Reset); }
		
		/**
		* @brief 5.26: Get the number of saved fingerprints
		* 
		* @param[out] count			The number of saved fingerprints?
		*/
		Status GetFingerCount(uint16_t *count) { return Command(System::Get_Count, nullptr, false, count, true); }
		
		/**
		* @brief 5.27: Get gain
		*/
		Status GetGain(uint8_t *shift, uint8_t *gain, uint8_t *pixel_ctrl)
		{
			uint8_t buf[3];
			const auto stat = Command(System::Get_Gain, nullptr, false, buf);
			*shift = buf[0];
			*gain = buf[1];
			*pixel_ctrl = buf[2];
			return stat;
		}
		
		/**
		* @brief 5.28: Get matching threshould
		*/
		Status GetThreshold(uint16_t *threshold) { return Command(System::Get_Threshold, nullptr, false, threshold, true); }
		
		/**
		* @brief 5.29: Set sleep mode
		*/
		Status Sleep(bool deep) { return Command(System::Sleep, &deep, false); }
		
		/**
		* @brief 5.30: Set the maximum number of enrollments
		* 
		* The manual specifies the maximum number of enrollments as DEFAULT_ENROLLMENTS but up to MAX_ENROLLMENTS has been accepted in testing.
		*/
		Status SetEnrollments(uint8_t num)
		{
			if (num < 1 || num > MAX_ENROLLMENTS)
				return Status::Invalid;
			
			auto stat = Command(System::Set_Enrollments, &num);
			if (stat == Status::Ok)
				m_maxEnrollments = num;
			
			return stat;
		}
		
		/**
		* @brief 5.31: Set the LED mode
		* 
		* @param p1 @ref LEDMode::Breathe mode: max. duty (0 - 100), @ref LEDMode::Flash mode: on time (×10ms), otherwise unused
		* @param p2 @ref LEDMode::Breathe mode: min. duty (0 - 100), @ref LEDMode::Flash mode: off time (×10ms), otherwise unused
		* @param p3 @ref LEDMode::Breathe mode: duty change rate (%/s, 0 - 100), @ref LEDMode::Flash mode: flash count, otherwise unused
		*/
		Status SetLED(LEDMode mode, LEDColor color, uint8_t p1 = 0, uint8_t p2 = 0, uint8_t p3 = 0)
		{
			uint8_t buf[System::Set_LED.sendLen] = { uint8_t(mode), uint8_t(color), p1, p2, p3 };
			return Command(System::Set_LED, buf);
		}
		
		/** 
		* @brief 5.32: Get system policy
		* 
		* @param[out] policy	The policy returned from the module.
		*/
		Status GetPolicy(uint32_t *policy) { return Command(System::Get_Policy, nullptr, false, policy, true); }
		
		/**
		* @brief 5.33: Set system policy
		*/
		Status SetPolicy(uint32_t policy) { return Command(System::Set_Policy, &policy, true); }
		
		/**
		* @brief 5.34: Read the ID of the module
		* 
		* @param id Must be at least 16 bytes long.
		* @note @p id will not be null-terminated.
		*/
		Status ReadId(char *id) { return Command(Maint::Read_ID, nullptr, false, id); }
		
		/**
		* @brief 5.36: Set baud rate
		*/
		Status SetBaudRate(uint32_t baudrate)
		{
			const auto stat = Command(Maint::Set_Baud, &baudrate, true);
			if (stat == Status::Ok)
			{
				const auto stat = p_uart->setBaud(baudrate);
				return stat == Adapter::Status::Ok ? Status::Ok : Status::Unknown;
			}
			
			return stat;
		}
		
		/**
		* @brief 5.37: Set password (permanent)
		*/
		Status SetPassPermanent(uint32_t pass)
		{
			const auto stat = Command(Maint::Set_Pass2, &pass, true);
			if (stat == Status::Ok)
				m_password = std::byteswap(pass);
			
			return stat;
		}
	};
	#endif	// defined(HAL_UART_MODULE_ENABLED)
}

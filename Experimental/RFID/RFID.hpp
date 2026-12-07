/**
* @file
* @important Add RFID.cpp to your project.
*/

#pragma once

#include "../../IO.hpp"
#include "../../Log.hpp"
#include "../../EDAC.hpp"

#include <optional>
#include <span>
#include <variant>



namespace STM32T::RFID
{
	static constexpr auto FDT_RX = std::chrono::duration<uint32_t, std::ratio<1, 13'560'000>>(1172);
	
	constexpr uint8_t
		b1 = 0b0000'0001, b2 = 0b0000'0010, b3 = 0b0000'0100, b4 = 0b0000'1000, b5 = 0b0001'0000, b6 = 0b0010'0000, b7 = 0b0100'0000, b8 = 0b1000'0000,
		b4321 = b4 | b3 | b2 | b1, b8765 = b8 | b7 | b6 | b5;
	
	class PICC;
	class MFClassic;
	
	class PCD
	{
		friend class STM32T::RFID::PICC;
		friend class STM32T::RFID::MFClassic;
		
	protected:
		static constexpr uint32_t DEFAULT_TRANSCEIVE_TIMEOUT = 36;
		
		enum class Status : uint8_t
		{
			OK				,	// Success
			ERROR			,	// Error in communication
			COLLISION		,	// Collission detected
			TIMEOUT			,	// Timeout in communication.
			NO_ROOM			,	// A buffer is not big enough.
			INTERNAL_ERROR	,	// Internal error in the code. Should not happen ;-)
			INVALID			,	// Invalid argument.
			CRC_WRONG		,	// The CRC_A does not match
		};
		
		static constexpr strv StatusName(Status stat)
		{
			switch (stat)
			{
				case Status::OK:				return "OK"sv;
				case Status::ERROR:				return "ERROR"sv;
				case Status::COLLISION:			return "COLLISION"sv;
				case Status::TIMEOUT:			return "TIMEOUT"sv;
				case Status::NO_ROOM:			return "NO_ROOM"sv;
				case Status::INTERNAL_ERROR:	return "INTERNAL_ERROR"sv;
				case Status::INVALID:			return "INVALID"sv;
				case Status::CRC_WRONG:			return "CRC_WRONG"sv;
				default:						return "UNKNOWN"sv;
			}
		}
		
		struct ATS
		{
			static constexpr size_t FS[16] = { 16, 24, 32, 40, 48, 64, 96, 128, 256, 257, 257, 257, 257, 257, 257, 257 };
			
			static constexpr uint8_t DEFAULT_FWI = 4;
			
			using duration_t = std::chrono::duration<uint32_t, std::ratio<1, 13'560'000>>;
			
			uint8_t TL;
			std::optional<uint8_t> T0, TA, TB, TC;
			std::vector<uint8_t> T1k;
			
			// Frame Size (-> PICC)
			constexpr uint8_t FSCI() const { return T0.value_or(2) & b4321; }
			constexpr size_t FSC() const { return FS[FSCI()]; }
			
			// DS, DR
			constexpr uint8_t DS() const { return (TA.value_or(0) >> 4) & 0b0111; }
			constexpr uint8_t DR() const { return TA.value_or(0) & 0b0111; }
			
			// Frame Waiting (PCD req -> PICC resp)
			constexpr uint8_t FWI() const { return TB ? *TB >> 4 : DEFAULT_FWI; }
			constexpr duration_t FWT() const { return duration_t(256 * 16 * pow(2, FWI())); }
			
			// Start-up Frame Guard Time (PICC ATS -> PCD req)
			constexpr uint8_t SFGI() const { return TB.value_or(0) & 0b1111; }
			constexpr duration_t SFGT() const
			{
				auto sfgi = SFGI();
				return duration_t{sfgi ? 256 * 16 * pow(2, sfgi) : 9 * 128 + 84};	// todo: check if this is correct.
			}
			
			template <Log::Level level = Log::Level::Debug>
			void Log() const
			{
				using namespace STM32T::Log::DefLog;
				using namespace std::chrono;
				
				LOG<level>("ATS:\n\tTL: %hhu", TL);
				
				if (T0)
					LOG_N<level>("\n\tT0: %#.8hhb (FSC: %zu)", *T0, FSC());
				else
					LOG_N<level>("\n\tT0: N/A");
				
				if (TA)
					LOG_N<level>("\n\tTA: %#.8hhb", *TA);
				else
					LOG_N<level>("\t\nTA: N/A");
				
				if (TB)
					LOG_N<level>("\n\tTB: %#.8hhb (FWT: %.1f ms, SFGT: %.1f ms)",
					*TB, duration_cast<duration<float, std::milli>>(FWT()).count(), duration_cast<duration<float, std::milli>>(SFGT()).count());
				else
					LOG_N<level>("\n\tTB: N/A");
				
				if (TC)
					LOG_N<level>("\n\tTC: %#.8hhb", *TC);
				else
					LOG_N<level>("\n\tTC: N/A");
				
				LOG_N<level>("\nHistorical bytes (%zu):\n", T1k.size());
				LOGA<level>(T1k.data(), T1k.size());
			}
		};
		
		static constexpr uint16_t CalculateCRC(const uint8_t *const data, const uint8_t length)
		{
			return reverse(SimpleCRC<uint16_t>(data, length, 0x1021, 0xC6C6, true));
		}
		
		/**
		* Transfers data to the MFRC522 FIFO, executes a command, waits for completion and transfers data back from the FIFO.
		* CRC validation can only be done if backData and backLen are specified.
		* 
		* @param command			The command to execute. One of the PCD_Command enums.
		* @param send				The data to transfer to the FIFO. @todo make the extent static?
		* @param addCRC				If true, computes and adds the CRC to the last 2 bytes before sending data.
		* @param backData			nullptr or pointer to buffer if data should be read back after executing the command.
		* @param[inout] backLen		Max number of bytes to write to *backData / The number of bytes returned.
		* @param[in] checkCRC		True => The last two bytes of the response is assumed to be a CRC_A that must be validated.
		* @param waitIRq			The bits in the ComIrqReg register that signals successful completion of the command.
		* @param[inout] validBits	The number of valid bits in the last byte. 0 for 8 valid bits.
		* @param[in] rxAlign		Defines the bit position in backData[0] for the first bit received. Default 0.
		* 
		* @retval STATUS_OK on success
		* @retval STATUS_??? otherwise.
		* @note The implementation must respect FDT.
		*/
		virtual Status Transceive(std::span<uint8_t> send, bool addCRC, uint8_t *backData, uint8_t *backLen, bool checkCRC = false,
			uint8_t *validBits = nullptr, uint8_t rxAlign = 0, const uint32_t timeout = DEFAULT_TRANSCEIVE_TIMEOUT) = 0;
		
		/**
		* @param rs		True: S-Block
		*/
		/*Status Transceive_L4(bool rs, std::span<const uint8_t> inf, std::op)
		{
			
		}*/
		
		/**
		* @retval The ATQA if there are any new (IDLE state) PICCs in the field. 0 otherwise
		*/
		virtual Status IsIdlePICC(uint16_t *atqa, bool onlyNew = true) = 0;
		
		/**
		* Transmits SELECT/ANTICOLLISION commands to select a single PICC.
		* Before calling this function the PICCs must be placed in the READY(*) state by calling PICC_RequestA() or PICC_WakeupA().
		* On success:
		* 		- The chosen PICC is in state ACTIVE(*) and all other PICCs have returned to state IDLE/HALT. (Figure 7 of the ISO/IEC 14443-3 draft.)
		* 		- The UID size and value of the chosen PICC is returned in *uid along with the SAK.
		* 
		* A PICC UID consists of 4, 7 or 10 bytes.
		* Only 4 bytes can be specified in a SELECT command, so for the longer UIDs two or three iterations are used.
		* 
		* @param[inout] id
		* @param[inout] idLen
		* @param[out] sak
		* @param validBits	- The number of known UID bits supplied in *id. Normally 0. If set you must also supply *idLen.
		* @return STATUS_OK on success, STATUS_??? otherwise.
		*/
		virtual Status PICC_Select(uint8_t *id, uint8_t *idLen, uint8_t *sak, uint8_t validBits = 0) = 0;
		
		/**
		* @param FSDI		Frame Size for proximity coupling Device Integer
		*/
		Status PICC_RATS(ATS *ats, uint8_t FSDI = 5, uint8_t CID = 0)
		{
			uint8_t cmd[4] = { 0xE0, static_cast<uint8_t>((FSDI << 4) | (CID & 0xF)) }, resp[64], respLen = sizeof(resp);
			
			if (const Status stat = Transceive({cmd, sizeof(cmd)}, true, resp, &respLen); stat != Status::OK)
				return stat;
			
			if (respLen < 3 || respLen - 2 != resp[0])
				return Status::ERROR;
			
			ats->TL = resp[0];
			
			if (ats->TL == 1)
				return Status::OK;
			
			ats->T0 = resp[1];
			
			const bool hasTA = *(ats->T0) & b5, hasTB = *(ats->T0) & b6, hasTC = *(ats->T0) & b7;
			const uint8_t nonHistLen = 2 + hasTA + hasTB + hasTC;
			
			if (*(ats->T0) & b8 || ats->TL < nonHistLen)
				return Status::ERROR;
			
			if (hasTA) ats->TA = resp[2];
			if (hasTB) ats->TB = resp[2 + hasTA];
			if (hasTC) ats->TC = resp[2 + hasTA + hasTB];
			
			if (ats->TL - nonHistLen)
				ats->T1k.assign(resp + nonHistLen, resp + ats->TL);
			
			return Status::OK;
		}
		
		Status PICC_PPS(std::optional<uint8_t> DSI_DRI, uint8_t CID = 0)
		{
			uint8_t
				cmd[5] = { static_cast<uint8_t>(0b1101'0000 | (CID & 0b111)), static_cast<uint8_t>(0b0000'0001 | (bool(DSI_DRI) << 4)) },
				len = 2;
			
			if (DSI_DRI)
				cmd[len++] = *DSI_DRI & 0b0000'1111;
			
			len += 2;	// CRC
			
			uint8_t resp[3], respLen = sizeof(resp);
			
			const Status stat = Transceive({cmd, size_t(len)}, true, resp, &respLen);
			if (stat != Status::OK)
				return stat;
			
			if (respLen != sizeof(resp) || resp[0] != cmd[0])
				return Status::ERROR;
			
			return Status::OK;
		}
		
		/**
		* @param keyB			Whether key A or key B should be used for authentication
		* @param blockAddr		The block number in the whole chip (not the block number in the sector).
		* @param key6			Pointer to the Crypteo1 key to use (6 bytes)
		* @param id4			The last 4 bytes of the UID
		*/
		virtual Status Classic_Authenticate(bool keyB, uint8_t blockAddr, const uint8_t *key6, const uint8_t *id4) = 0;
		
	public:
		/**
		* Sends REQA command and automatically selects a PICC (if available).
		* @note The lifetime of @p pcd must be more than the lifetime of the returned PICC.
		*/
		std::optional<PICC> SelectPICC();
	};
	
	class MFRC522 : public PCD
	{
		// todo: adjust all SPI timeouts
		SPI_HandleTypeDef *p_spi;
		IO m_cs;
		
		enum class Reg : uint8_t
		{
			// Page 0: Command and status
			Reserved = 0x00, Command, ComlEn, DivlEn, ComIrq, DivIrq, Error, Status1, Status2, FIFOData, FIFOLevel, WaterLevel, Control, BitFraming, Coll,
			
			// Page 1: Command
			Mode = 0x11, TxMode, RxMode, TxControl, TxASK, TxSel, RxSel, RxThreshold, Demod, MfTx = 0x1C, MfRx, SerialSpeed = 0x1F,
			
			// Page 2: Configuration
			CRCResultH = 0x21, CRCResultL, ModWidth = 0x24, RFCfg = 0x26, GsN, CWGsP, ModGs, TMode, TPrescaler, TReloadH, TReloadL, TCounterValH, TCounterValL,
			
			// Page 3: Test register
			TestSel1 = 0x31, TestSel2, TestPinEn, TestPinValue, TestBus, AutoTest, Version, AnalogTest, TestDAC1, TestDAC2, TestADC
		};
		
		enum class Cmd : uint8_t
		{
			Idle, Mem, GenRandomID, CalcCRC, Transmit, NoCmdChange = 0b0111, Receive, Transceive = 0b1100, MFAuthent = 0b1110, SoftReset
		};
		
		enum CmdPICC : uint8_t
		{
			// The commands used by the PCD to manage communication with several PICCs (ISO 14443-3, Type A, section 6.4)
			REQA			= 0x26,		// REQuest command, Type A. Invites PICCs in state IDLE to go to READY and prepare for anticollision or selection. 7 bit frame.
			WUPA			= 0x52,		// Wake-UP command, Type A. Invites PICCs in state IDLE and HALT to go to READY(*) and prepare for anticollision or selection. 7 bit frame.
			CT				= 0x88,		// Cascade Tag. Not really a command, but used during anti collision.
			SEL_CL1			= 0x93,		// Anti collision/Select, Cascade Level 1
			SEL_CL2			= 0x95,		// Anti collision/Select, Cascade Level 2
			SEL_CL3			= 0x97,		// Anti collision/Select, Cascade Level 3
			HLTA			= 0x50,		// HaLT command, Type A. Instructs an ACTIVE PICC to go to state HALT.
			RATS			= 0xE0,     // Request command for Answer To Reset.
			// The commands used for MIFARE Classic (from http://www.mouser.com/ds/2/302/MF1S503x-89574.pdf, Section 9)
			// Use PCD_MFAuthent to authenticate access to a sector, then use these commands to read/write/modify the blocks on the sector.
			// The read/write commands can also be used for MIFARE Ultralight.
			MF_AUTH_KEY_A	= 0x60,		// Perform authentication with Key A
			MF_AUTH_KEY_B	= 0x61,		// Perform authentication with Key B
			MF_READ			= 0x30,		// Reads one 16 byte block from the authenticated sector of the PICC. Also used for MIFARE Ultralight.
			MF_WRITE		= 0xA0,		// Writes one 16 byte block to the authenticated sector of the PICC. Called "COMPATIBILITY WRITE" for MIFARE Ultralight.
			MF_DECREMENT	= 0xC0,		// Decrements the contents of a block and stores the result in the internal data register.
			MF_INCREMENT	= 0xC1,		// Increments the contents of a block and stores the result in the internal data register.
			MF_RESTORE		= 0xC2,		// Reads the contents of a block into the internal data register.
			MF_TRANSFER		= 0xB0,		// Writes the contents of the internal data register to a block.
			// The commands used for MIFARE Ultralight (from http://www.nxp.com/documents/data_sheet/MF0ICU1.pdf, Section 8.6)
			// The PICC_CMD_MF_READ and PICC_CMD_MF_WRITE can also be used for MIFARE Ultralight.
			UL_WRITE		= 0xA2		// Writes one 4 byte page to the PICC.
		};
		
		static constexpr uint8_t Addr4Read(const Reg reg) { return 0b1000'0000 | (static_cast<uint8_t>(reg) << 1); }
		static constexpr uint8_t Addr4Write(const Reg reg) { return static_cast<uint8_t>(reg) << 1; }
		
		uint8_t Read(const Reg reg)
		{
			uint8_t send[2] = { Addr4Read(reg), 0 }, recv[2] = { 0 };
			
			m_cs.Reset();
			HAL_SPI_TransmitReceive(p_spi, send, recv, 2, HAL_MAX_DELAY);
			m_cs.Set();
			
			return recv[1];
		}
		
		/**
		* @param count - must be <= 64.
		*/
		void Read(const Reg reg, uint8_t *vals, const size_t count)
		{
			if (count > 64 || count < 1)
				return;
			
			uint8_t addr[64 + 1];
			memset(addr, Addr4Read(reg), count);
			addr[count] = 0;
			
			m_cs.Reset();
			
			HAL_SPI_Transmit(p_spi, addr, 1, HAL_MAX_DELAY);
			HAL_SPI_TransmitReceive(p_spi, addr + 1, vals, count, HAL_MAX_DELAY);
			
			m_cs.Set();
		}
		
		void Read(Reg reg, uint8_t *const vals, const uint8_t count, uint8_t rxAlign)
		{
			if (count > 64 || count < 1)
				return;
			
			uint8_t addr[64 + 1];
			memset(addr, Addr4Read(reg), count);
			addr[count] = 0;
			
			m_cs.Reset();
			
			HAL_SPI_Transmit(p_spi, addr, 1, HAL_MAX_DELAY);
			
			uint8_t first, mask = 0xFF << rxAlign;
			HAL_SPI_TransmitReceive(p_spi, addr + 1, &first, 1, HAL_MAX_DELAY);
			vals[0] = (vals[0] & ~mask) | (first & mask);
			
			HAL_SPI_TransmitReceive(p_spi, addr + 2, vals + 1, count - 1, HAL_MAX_DELAY);
			
			m_cs.Set();
		}
		
		void Write(const Reg reg, const uint8_t val)
		{
			uint8_t send[2] = { Addr4Write(reg), val };
			
			m_cs.Reset();
			HAL_SPI_Transmit(p_spi, send, 2, HAL_MAX_DELAY);
			m_cs.Set();
		}
		
		void Write(const Reg reg, const uint8_t *const vals, const size_t count)
		{
			uint8_t addr = Addr4Write(reg);
			
			m_cs.Reset();
			HAL_SPI_Transmit(p_spi, &addr, 1, HAL_MAX_DELAY);
			HAL_SPI_Transmit(p_spi, vals, count, HAL_MAX_DELAY);
			m_cs.Set();
		}
		
		void WriteBits(const Reg reg, uint8_t bits, const uint8_t mask)
		{
			bits &= mask;
			const uint8_t val = Read(reg);
			
			if ((val & mask) != bits)
				Write(reg, (val & ~mask) | bits);
		}
		
		void SetBits(const Reg reg, const uint8_t mask) { WriteBits(reg, 0xFF, mask); }
		void ClearBits(const Reg reg, const uint8_t mask) { WriteBits(reg, 0, mask); }
		
		bool Wait(const Reg reg, const uint8_t val, const uint16_t timeout_us)
		{
			const uint32_t start = Time::GetCycle();
			while (Read(reg) != val)
			{
				if (Time::Elapsed_us(start, timeout_us))
					return false;
			}
			
			return true;
		}
		
		bool WaitForBits(const Reg reg, const uint8_t mask, const uint8_t bits, const uint16_t timeout_us)
		{
			const uint32_t start = Time::GetCycle();
			while ((Read(reg) & mask) != bits)
			{
				if (Time::Elapsed_us(start, timeout_us))
					return false;
			}
			
			return true;
		}
		
		void Command(Cmd cmd) { Write(Reg::Command, static_cast<uint8_t>(cmd)); }
		
		//------------------------------------------------------------------------------------------------------------------------------------------------------
		
		/**
		* Transfers data to the MFRC522 FIFO, executes a command, waits for completion and transfers data back from the FIFO.
		* CRC validation can only be done if backData and backLen are specified.
		* 
		* @param command			The command to execute. One of the PCD_Command enums.
		* @param send				The data to transfer to the FIFO. @todo make the extent static?
		* @param backData			nullptr or pointer to buffer if data should be read back after executing the command.
		* @param[inout] backLen		Max number of bytes to write to *backData / The number of bytes returned.
		* @param waitIRq			The bits in the ComIrqReg register that signals successful completion of the command.
		* @param[inout] validBits	The number of valid bits in the last byte. 0 for 8 valid bits.
		* @param[in] rxAlign		Defines the bit position in backData[0] for the first bit received. Default 0.
		* @param[in] checkCRC		True => The last two bytes of the response is assumed to be a CRC_A that must be validated.
		* 
		* @retval STATUS_OK on success
		* @retval STATUS_??? otherwise.
		*/
		Status PCD_CommunicateWithPICC(Cmd command, const std::span<const uint8_t> send, uint8_t *backData, uint8_t *backLen,
			uint8_t waitIRq, uint8_t *validBits = nullptr, uint8_t rxAlign = 0, bool checkCRC = false, const uint32_t timeout = DEFAULT_TRANSCEIVE_TIMEOUT)
		{
			static Time::HighResClock::time_point s_lastRx;
			
			// Prepare values for BitFramingReg
			uint8_t txLastBits = validBits ? *validBits : 0;
			uint8_t bitFraming = (rxAlign << 4) + txLastBits;		// RxAlign = BitFramingReg[6..4]. TxLastBits = BitFramingReg[2..0]
			
			Command(Cmd::Idle);										// Stop any active command.
			Write(Reg::ComIrq, 0x7F);								// Clear all seven interrupt request bits
			Write(Reg::FIFOLevel, 0x80);							// FlushBuffer = 1, FIFO initialization
			Write(Reg::FIFOData, send.data(), send.size());			// Write sendData to the FIFO
			Write(Reg::BitFraming, bitFraming);						// Bit adjustments
			Command(command);										// Execute the command
			
			if (command == Cmd::Transceive)
			{
				Time::HighResClock::sleep_after(s_lastRx, FDT_RX);
				SetBits(Reg::BitFraming, 0x80);						// StartSend=1, transmission of data starts
				
				const uint32_t start = HAL_GetTick();
				do
				{
					const uint8_t n = Read(Reg::ComIrq);
					if (n & 0b0100'0000)	// TxIRq
						break;
				}
				while (HAL_GetTick() - start <= 5);
			}
			
			// Wait here for the command to complete. The bits specified in the
			// `waitIRq` parameter define what bits constitute a completed command.
			// When they are set in the ComIrqReg register, then the command is
			// considered complete.
			
			const uint32_t deadline_start = HAL_GetTick();
			bool completed = false;
			
			do
			{
				uint8_t n = Read(Reg::ComIrq);		// ComIrqReg[7..0] bits are: Set1 TxIRq RxIRq IdleIRq HiAlertIRq LoAlertIRq ErrIRq TimerIRq
				
				if (n & 0x20)	// RxIRq
					s_lastRx = Time::HighResClock::now();
				
				if (n & waitIRq)					// One of the interrupts that signal success has been set.
				{
					completed = true;
					break;
				}
			}
			while (HAL_GetTick() - deadline_start <= timeout);
			
			// Nothing happened. Communication with the MFRC522 might be down.
			if (!completed)
				return Status::TIMEOUT;
			
			// Stop now if any errors except collisions were detected.
			uint8_t errorRegValue = Read(Reg::Error);	// ErrorReg[7..0] bits are: WrErr TempErr reserved BufferOvfl CollErr CRCErr ParityErr ProtocolErr
			if (errorRegValue & 0x13)					// BufferOvfl ParityErr ProtocolErr
				return Status::ERROR;
			
			uint8_t _validBits = 0;
			
			// If the caller wants data back, get it from the MFRC522.
			if (backData && backLen)
			{
				uint8_t n = Read(Reg::FIFOLevel);	// Number of bytes in the FIFO
				if (n > *backLen)
					return Status::NO_ROOM;
				
				*backLen = n;								// Number of bytes returned
				Read(Reg::FIFOData, backData, n, rxAlign);	// Get received data from FIFO
				_validBits = Read(Reg::Control) & 0x07;		// RxLastBits[2:0] indicates the number of valid bits in the last received byte. If this value is 000b, the whole byte is valid.
				if (validBits)
					*validBits = _validBits;
			}
			
			// Tell about collisions
			if (errorRegValue & 0x08)		// CollErr
				return Status::COLLISION;
			
			// Perform CRC_A validation if requested.
			if (backData && backLen && checkCRC)
			{
				// We need at least the CRC_A value and all 8 bits of the last byte must be received.
				if (*backLen < 2 || _validBits != 0)
					return Status::CRC_WRONG;
				
				// Verify CRC_A - do our own calculation and store the control in controlBuffer.
				const uint16_t control = CalculateCRC(&backData[0], *backLen - 2);
				
				if (pack_le<uint16_t>(&backData[*backLen - 2]) != control)
					return Status::CRC_WRONG;
			}
			
			return Status::OK;
		}
		
		Status Transceive(std::span<uint8_t> send, bool addCRC, uint8_t *backData, uint8_t *backLen, bool checkCRC = false,
			uint8_t *validBits = nullptr, uint8_t rxAlign = 0, const uint32_t timeout = DEFAULT_TRANSCEIVE_TIMEOUT) override
		{
			if (addCRC)
			{
				if (send.size() < 2)
					return Status::INVALID;
				
				unpack_le(std::to_address(send.end()) - 2, CalculateCRC(send.data(), send.size() - 2));
			}
			
			uint8_t waitIRq = 0x30;		// Idle, Rx
			return PCD_CommunicateWithPICC(Cmd::Transceive, send, backData, backLen, waitIRq, validBits, rxAlign, checkCRC, timeout);
		}
		
		/**
		* Transmits REQA or WUPA commands.
		* Beware: When two PICCs are in the field at the same time I often get STATUS_TIMEOUT - probably due do bad antenna design.
		* 
		* @param command	The command to send - PICC_CMD_REQA or PICC_CMD_WUPA
		* @return A pair of {STATUS_OK on success, STATUS_??? otherwise, The ATQA returned or 0 in case of error}.
		*/
		Status PICC_REQA_or_WUPA(uint8_t command, uint16_t *atqa)
		{
			uint8_t bufferSize = sizeof(*atqa);
			
			ClearBits(Reg::Status2, 0x08);				// MFCrypto1On
			ClearBits(Reg::Coll, 0x80);					// ValuesAfterColl=1 => Bits received after collision are cleared.
			uint8_t validBits = 7;						// Short frame (7 bits)
			const Status status = Transceive({&command, 1u}, false, reinterpret_cast<uint8_t *>(&atqa), &bufferSize, false, &validBits);
			
			if (status != Status::OK)	// todo: check COLLISION as well?
				return status;
			
			if (bufferSize != 2 || validBits != 0)		// ATQA must be exactly 16 bits.
				return Status::ERROR;
			
			return Status::OK;
		}
		
		Status IsIdlePICC(uint16_t *atqa, bool onlyNew) override
		{
			// Reset baud rates
			Write(Reg::TxMode, 0);
			Write(Reg::RxMode, 0);
			Write(Reg::ModWidth, 0x26);
			
			const Status stat = PICC_REQA_or_WUPA(onlyNew ? CmdPICC::REQA : CmdPICC::WUPA, atqa);
			return stat;
		}
		
		Status PICC_Select(uint8_t *id, uint8_t *idLen, uint8_t *sak, uint8_t validBits = 0) override
		{
			bool uidComplete, selectDone, useCascadeTag;
			uint8_t cascadeLevel = 1;
			Status result;
			uint8_t count;
			uint8_t checkBit;
			uint8_t index;
			uint8_t uidIndex;				// The first index in picc->uidByte[] that is used in the current Cascade Level.
			int8_t currentLevelKnownBits;	// The number of known UID bits in the current Cascade Level.
			uint8_t buffer[9];				// The SELECT/ANTICOLLISION commands uses a 7 byte standard frame + 2 bytes CRC_A
			uint8_t bufferUsed;				// The number of bytes used in the buffer, ie the number of bytes to transfer to the FIFO.
			uint8_t rxAlign;				// Used in BitFramingReg. Defines the bit position for the first bit received.
			uint8_t txLastBits;				// Used in BitFramingReg. The number of valid bits in the last transmitted byte. 
			uint8_t *responseBuffer;
			uint8_t responseLength;
			
			// Description of buffer structure:
			//		Byte 0: SEL 				Indicates the Cascade Level: PICC_CMD_SEL_CL1, PICC_CMD_SEL_CL2 or PICC_CMD_SEL_CL3
			//		Byte 1: NVB					Number of Valid Bits (in complete command, not just the UID): High nibble: complete bytes, Low nibble: Extra bits. 
			//		Byte 2: UID-data or CT		See explanation below. CT means Cascade Tag.
			//		Byte 3: UID-data
			//		Byte 4: UID-data
			//		Byte 5: UID-data
			//		Byte 6: BCC					Block Check Character - XOR of bytes 2-5
			//		Byte 7: CRC_A
			//		Byte 8: CRC_A
			// The BCC and CRC_A are only transmitted if we know all the UID bits of the current Cascade Level.
			//
			// Description of bytes 2-5: (Section 6.5.4 of the ISO/IEC 14443-3 draft: UID contents and cascade levels)
			//		UID size	Cascade level	Byte2	Byte3	Byte4	Byte5
			//		========	=============	=====	=====	=====	=====
			//		 4 bytes		1			uid0	uid1	uid2	uid3
			//		 7 bytes		1			CT		uid0	uid1	uid2
			//						2			uid3	uid4	uid5	uid6
			//		10 bytes		1			CT		uid0	uid1	uid2
			//						2			CT		uid3	uid4	uid5
			//						3			uid6	uid7	uid8	uid9
			
			// Sanity checks
			if (validBits > 80)
				return Status::INVALID;
			
			// Prepare MFRC522
			ClearBits(Reg::Status2, 0x08);		// MFCrypto1On
			ClearBits(Reg::Coll, 0x80);			// ValuesAfterColl=1 => Bits received after collision are cleared.
			
			// Repeat Cascade Level loop until we have a complete UID.
			uidComplete = false;
			while (!uidComplete)
			{
				// Set the Cascade Level in the SEL byte, find out if we need to use the Cascade Tag in byte 2.
				switch (cascadeLevel)
				{
					case 1:
						buffer[0] = CmdPICC::SEL_CL1;
						uidIndex = 0;
						useCascadeTag = validBits && *idLen > 4;	// When we know that the UID has more than 4 bytes
						break;
					
					case 2:
						buffer[0] = CmdPICC::SEL_CL2;
						uidIndex = 3;
						useCascadeTag = validBits && *idLen > 7;	// When we know that the UID has more than 7 bytes
						break;
					
					case 3:
						buffer[0] = CmdPICC::SEL_CL3;
						uidIndex = 6;
						useCascadeTag = false;						// Never used in CL3.
						break;
					
					default:
						return Status::INTERNAL_ERROR;
						break;
				}
				
				// How many UID bits are known in this Cascade Level?
				currentLevelKnownBits = validBits - (8 * uidIndex);
				if (currentLevelKnownBits < 0)
					currentLevelKnownBits = 0;
				
				// Copy the known bits from picc->uidByte[] to buffer[]
				index = 2; // destination index in buffer[]
				if (useCascadeTag)
					buffer[index++] = CmdPICC::CT;
				
				uint8_t bytesToCopy = currentLevelKnownBits / 8 + (currentLevelKnownBits % 8 ? 1 : 0); // The number of bytes needed to represent the known bits for this level.
				if (bytesToCopy)
				{
					uint8_t maxBytes = useCascadeTag ? 3 : 4; // Max 4 bytes in each Cascade Level. Only 3 left if we use the Cascade Tag
					if (bytesToCopy > maxBytes)
						bytesToCopy = maxBytes;
					
					for (count = 0; count < bytesToCopy; count++)
						buffer[index++] = id[uidIndex + count];
				}
				
				// Now that the data has been copied we need to include the 8 bits in CT in currentLevelKnownBits
				if (useCascadeTag)
					currentLevelKnownBits += 8;
				
				// Repeat anti collision loop until we can transmit all UID bits + BCC and receive a SAK - max 32 iterations.
				selectDone = false;
				while (!selectDone)
				{
					// Find out how many bits and bytes to send and receive.
					if (currentLevelKnownBits >= 32)	// All UID bits in this Cascade Level are known. This is a SELECT.
					{
						//Serial.print(F("SELECT: currentLevelKnownBits=")); Serial.println(currentLevelKnownBits, DEC);
						buffer[1] = 0x70; // NVB - Number of Valid Bits: Seven whole bytes
						// Calculate BCC - Block Check Character
						buffer[6] = buffer[2] ^ buffer[3] ^ buffer[4] ^ buffer[5];
						// Calculate CRC_A
						unpack_le<uint16_t>(&buffer[7], CalculateCRC(buffer, 7));
						result = Status::OK;
						
						txLastBits		= 0; // 0 => All 8 bits are valid.
						bufferUsed		= 9;
						// Store response in the last 3 bytes of buffer (BCC and CRC_A - not needed after tx)
						responseBuffer	= &buffer[6];
						responseLength	= 3;
					}
					else	// This is an ANTICOLLISION.
					{
						//Serial.print(F("ANTICOLLISION: currentLevelKnownBits=")); Serial.println(currentLevelKnownBits, DEC);
						txLastBits		= currentLevelKnownBits % 8;
						count			= currentLevelKnownBits / 8;	// Number of whole bytes in the UID part.
						index			= 2 + count;					// Number of whole bytes: SEL + NVB + UIDs
						buffer[1]		= (index << 4) + txLastBits;	// NVB - Number of Valid Bits
						bufferUsed		= index + (txLastBits ? 1 : 0);
						// Store response in the unused part of buffer
						responseBuffer	= &buffer[index];
						responseLength	= sizeof(buffer) - index;
					}
					
					// Set bit adjustments
					rxAlign = txLastBits;											// Having a separate variable is overkill. But it makes the next line easier to read.
					Write(Reg::BitFraming, (rxAlign << 4) + txLastBits);			// RxAlign = BitFramingReg[6..4]. TxLastBits = BitFramingReg[2..0]
					
					// Transmit the buffer and receive the response.
					result = PCD_CommunicateWithPICC(Cmd::Transceive, std::span<const uint8_t>{buffer, size_t(bufferUsed)}, responseBuffer, &responseLength, 0x30, &txLastBits, rxAlign);
					if (result == Status::COLLISION)	// More than one PICC in the field => collision.
					{
						uint8_t valueOfCollReg = Read(Reg::Coll); // CollReg[7..0] bits are: ValuesAfterColl reserved CollPosNotValid CollPos[4:0]
						if (valueOfCollReg & 0x20)		// CollPosNotValid
							return Status::COLLISION;	// Without a valid collision position we cannot continue
						
						uint8_t collisionPos = valueOfCollReg & 0x1F; // Values 0-31, 0 means bit 32.
						if (collisionPos == 0)
							collisionPos = 32;
						
						if (collisionPos <= currentLevelKnownBits)	// No progress - should not happen 
							return Status::INTERNAL_ERROR;
						
						// Choose the PICC with the bit set.
						currentLevelKnownBits	= collisionPos;
						count			= currentLevelKnownBits % 8; // The bit to modify
						checkBit		= (currentLevelKnownBits - 1) % 8;
						index			= 1 + (currentLevelKnownBits / 8) + (count ? 1 : 0); // First byte is index 0.
						buffer[index]	|= (1 << checkBit);
					}
					else if (result != Status::OK)
						return result;
					else	// STATUS_OK
					{
						if (currentLevelKnownBits >= 32)	// This was a SELECT.
							selectDone = true;				// No more anticollision; we continue below outside the while.
						else								// This was an ANTICOLLISION.
							// We now have all 32 bits of the UID in this Cascade Level
							currentLevelKnownBits = 32;
							// Run loop again to do the SELECT.
					}
				} // End of while (!selectDone)
				
				// We do not check the CBB - it was constructed by us above.
				
				// Copy the found UID bytes from buffer[] to picc->uidByte[]
				index			= (buffer[2] == CmdPICC::CT) ? 3 : 2; // source index in buffer[]
				bytesToCopy		= (buffer[2] == CmdPICC::CT) ? 3 : 4;
				for (count = 0; count < bytesToCopy; count++)
					id[uidIndex + count] = buffer[index++];
				
				// Check response SAK (Select Acknowledge)
				if (responseLength != 3 || txLastBits != 0)		// SAK must be exactly 24 bits (1 byte + CRC_A).
					return Status::ERROR;
				
				// Verify CRC_A - do our own calculation and store the control in buffer[2..3] - those bytes are not needed anymore.
				unpack_le<uint16_t>(&buffer[2], CalculateCRC(responseBuffer, 1));
				result = Status::OK;
				
				if ((buffer[2] != responseBuffer[1]) || (buffer[3] != responseBuffer[2]))
					return Status::CRC_WRONG;
				
				if (responseBuffer[0] & 0x04)	// Cascade bit set - UID not complete yes
					cascadeLevel++;
				else
				{
					uidComplete = true;
					*sak = responseBuffer[0];
				}
			} // End of while (!uidComplete)
			
			// Set correct picc->size
			*idLen = 3 * cascadeLevel + 1;

			return Status::OK;
		}
		
		Status Classic_Authenticate(bool keyB, uint8_t blockAddr, const uint8_t *key6, const uint8_t *id4) override
		{
			// Build command buffer
			uint8_t send[12] = { uint8_t(0x60 + keyB), blockAddr };
			
			std::memcpy(send + 2, key6, 6);
			
			// Use the last uid bytes as specified in http://cache.nxp.com/documents/application_note/AN10927.pdf
			// section 3.2.5 "MIFARE Classic Authentication".
			// The only missed case is the MF1Sxxxx shortcut activation,
			// but it requires cascade tag (CT) byte, that is not part of uid.
			std::memcpy(send + 8, id4, 4);	// The last 4 bytes of the UID
			
			// Start the authentication.
			return PCD_CommunicateWithPICC(Cmd::MFAuthent, {send, sizeof(send)}, nullptr, nullptr, 0x10, nullptr, 0, false, 4);		// IdleIRq
		}
		
	public:
		static constexpr size_t SELF_TEST_RESULT_SIZE = 64;
		
		MFRC522(SPI_HandleTypeDef *spi, IO cs) : p_spi(spi), m_cs(cs) {}
		~MFRC522() {}
		
		void Init()
		{
			Time::Init();
			
			Write(Reg::ModWidth, 0x26);
			//Write(Reg::RxSel, 0x81);
			Write(Reg::RxThreshold, 0x14);
			
			Write(Reg::TxASK, 0x40);				// Default 0x00. Force a 100 % ASK modulation independent of the ModGsPReg register setting
			Write(Reg::Mode, 0x3D);					// Default 0x3F. Set the preset value for the CRC coprocessor for the CalcCRC command to 0x6363 (ISO 14443-3 part 6.2.4)
			WriteBits(Reg::TxControl, 0b11, 0b11);	// Enable the antenna driver pins TX1 and TX2 (they were disabled by the reset)
		}
		
		bool SoftReset()
		{
			Command(Cmd::SoftReset);
			HAL_Delay(1);
			return WaitForBits(Reg::Command, 0b0001'0000, 0, 38);	// fixme: If powered down, returns 0 anyways.
		}
		
		void SelfTest(uint8_t (&result)[SELF_TEST_RESULT_SIZE])
		{
			SoftReset();
			
			uint8_t ZEROS[25] = { 0 };
			Write(Reg::FIFOData, ZEROS, std::size(ZEROS));
			Command(Cmd::Mem);
			Write(Reg::AutoTest, 0b0000'1001);
			Write(Reg::FIFOData, 0);
			Command(Cmd::CalcCRC);
			Wait(Reg::FIFOLevel, 64, 1'000);
			
			Command(Cmd::Idle);
			Read(Reg::FIFOData, result, SELF_TEST_RESULT_SIZE);
			Write(Reg::AutoTest, 0b0100'0000);
		}
		
		uint8_t Version()
		{
			return Read(Reg::Version);
		}
	};
	
	class PICC
	{
	public:
		enum class Type : uint8_t
		{
			UNKNOWN,
			INCOMPLETE,
			MF_CL_1K, MF_CL_2K, MF_CL_4K,
			MF_CL_1K_SMX, MF_CL_4K_SMX,
			MF_UL_EV1, MF_UL_AES,
			MF_PL_2K_SL2, MF_PL_4K_SL2,
			MF_PL_EV1_2K_SL3, MF_PL_EV1_4K_SL3,
			MF_PL_EV2_2K_SL3, MF_PL_EV2_4K_SL3,
			MF_DF_EV1_256B, MF_DF_EV1_2K, MF_DF_EV1_4K, MF_DF_EV1_8K,
			MF_DF_EV2_2K, MF_DF_EV2_4K, MF_DF_EV2_8K, MF_DF_EV2_16K, MF_DF_EV2_32K,
			MF_DF_EV3_2K, MF_DF_EV3_4K, MF_DF_EV3_8K,
			MF_DFL,
			MF_DUOX_2K, MF_DUOX_4K, MF_DUOX_8K, MF_DUOX_16K,
			MF_MINI,
			NTAG213, NTAG215, NTAG216, NTAG2xx,
			NTAG_I2C_PL,
			NTAG4xx,
			NTAG_X_DNA,
			TNP,					// TagNPlay (TNP3xxx)
		};
		
	private:
		friend class STM32T::RFID::PCD;
		friend class STM32T::RFID::MFClassic;
		
		struct VerInfoL3 { uint8_t vendorId, type, subType, majorVersion, minorVersion, storageSize, protocol; };
		struct VerInfo { uint8_t vendorId, type, subType, majorVersion, minorVersion, storageSize, protocol; };	// todo: update
		
		PCD *p_pcd;
		uint16_t m_atqa;
		uint8_t
			m_sak = b3,		// The SAK (Select acknowledge) byte returned from the PICC after successful selection.
			m_idLen = 0,	// Number of bytes in the UID. 4, 7 or 10.
			m_id[10];
		
		bool m_selected = false;
		
		Type m_type = Type::UNKNOWN;
		
		PICC(PCD *pcd) : p_pcd(pcd) {}
		
		std::optional<VerInfoL3> NXP_GET_VERSION_L3()
		{
			uint8_t buf[10] = { 0x60 }, len = sizeof(buf);
			
			const PCD::Status stat = p_pcd->Transceive({buf, 3u}, true, buf, &len);
			if (stat != PCD::Status::OK)
				return std::nullopt;
			
			if (len != sizeof(buf) || buf[0] != 0x00 || buf[7] != 0x03)
				return std::nullopt;
			
			VerInfoL3 info;
			memcpy(&info, buf + 1, sizeof(info));
			
			return std::move(info);
		}
		
		std::optional<VerInfo> NXP_GET_VERSION_L4()
		{
			// todo: I-Block
			uint8_t cmd[5] = { 0x90, 0x60, 0x00, 0x00, 0x00 };
			
			uint8_t resp[9], respLen = sizeof(resp);
			
			const PCD::Status stat = p_pcd->Transceive({cmd, sizeof(cmd)}, false, resp, &respLen);
			if (stat != MFRC522::Status::OK)
			{
				return std::nullopt;
			}
			if (respLen != sizeof(resp))	// || resp[6] != 0x05)
				return std::nullopt;
			
			const uint16_t status = pack_le<uint16_t>(resp + respLen - 2);
			if (status != 0x9100 && status != 0x91AF)
				return std::nullopt;
			
			VerInfo info;
			memcpy(&info, resp, sizeof(info));
			
			return std::move(info);
		}
		
		bool Select()
		{
			auto stat = p_pcd->IsIdlePICC(&m_atqa);
			if (stat != PCD::Status::OK && stat != PCD::Status::COLLISION)
				return false;
			
			if (p_pcd->PICC_Select(m_id, &m_idLen, &m_sak, m_idLen * 8) != PCD::Status::OK)
				return false;
			
			m_selected = true;
			return true;
		}
		
	public:
		bool operator==(const PICC &other) const
		{
			return p_pcd == other.p_pcd && m_type == other.m_type && m_sak == other.m_sak
				&& m_idLen == other.m_idLen && memcmp(m_id, other.m_id, m_idLen) == 0;
		}
		
		bool operator!=(const PICC &other) const { return !operator==(other); }
		
		/**
		* Determines whether the PICC supports ISO 14443-4 based on the SAK.
		* @note Some PICCs support ISO 14443-4 despite the SAK not showing it.
		*/
		[[gnu::pure, gnu::always_inline]] constexpr bool isISO_14443_4() const { return m_sak & b6; }
		
		[[gnu::pure, gnu::always_inline]] std::span<const uint8_t> id() const { return {m_id, size_t(m_idLen)}; }
		
		[[gnu::pure, gnu::always_inline]] uint8_t sak() const { return m_sak; }
		
		[[gnu::pure, gnu::always_inline]] Type type() const { return m_type; }
		
		/**
		* Based on NXP AN10833 Fig. 1. Sets the type of the PICC. It can only be called once after the PICC is selected.
		* 
		* @note The type of the PICC is determined partly based on the SAK returned after selecting it.
		* The SAK contains proprietary information and the actual type of the PICC cannot be guaranteed in some cases.
		* @note Modifies the state of the PICC. It might send RATS and PPS commands which prohibits you from sending them again.
		*/
		void CheckType()
		{
			if (m_sak & b3 || !m_idLen)
			{
				m_type = Type::INCOMPLETE;
				return;
			}
			
			m_type = Type::UNKNOWN;
			
			if (m_sak & b2)	// non-NXP
				return;
			
			if (m_sak & b4)							// 0bxxxx'100x
			{
				if (m_sak & b5)						// 0bxxx1'100x
				{
					if (m_sak & b1)					// 0bxxx1'1001
					{
						if (m_sak == 0x19)
							m_type = Type::MF_CL_2K;
					}
					else							// 0bxxx1'1000
					{
						if (m_sak & b6)				// 0bxx11'1000
						{
							if (m_sak == 0x38)
								m_type = Type::MF_CL_4K_SMX;
						}
						else						// 0bxx01'1000
						{
							MFRC522::ATS ats;
							
							if (p_pcd->PICC_RATS(&ats) == MFRC522::Status::OK)
								return;		// todo: GET_VERSION_L4
							
							if (m_sak == 0x18)
							{
								m_type = Type::MF_CL_4K;
								m_selected = false;
							}
						}
					}
				}
				else								// 0bxxx0'100x
				{
					if (m_sak & b1)					// 0bxxx0'1001
					{
						if (m_sak == 0x09)
							m_type = Type::MF_MINI;
					}
					else							// 0bxxx0'1000
					{
						if (m_sak & b6)				// 0bxx10'1000
						{
							if (m_sak == 0x28)
								m_type = Type::MF_CL_1K_SMX;
						}
						else						// 0bxx00'1000
						{
							MFRC522::ATS ats;
							
							if (p_pcd->PICC_RATS(&ats) == MFRC522::Status::OK)
								return;		// todo: GET_VERSION_L4
							
							if (m_sak == 0x08)
							{
								m_type = Type::MF_CL_1K;
								m_selected = false;
							}
						}
					}
				}
			}
			else									// 0bxxxx'000x
			{
				if (m_sak & b5)						// 0bxxx1'000x
				{
					if (m_sak & b1)					// 0bxxx1'0001
					{
						if (m_sak == 0x11)
							m_type = Type::MF_PL_4K_SL2;
					}
					else							// 0bxxx1'0000
					{
						if (m_sak == 0x10)
							m_type = Type::MF_PL_2K_SL2;
					}
				}
				else								// 0bxxx0'000x
				{
					if (m_sak & b1)					// 0bxxx0'0001
						m_type = Type::TNP;
					else							// 0bxxx0'0000
					{
						if (m_sak & b6)				// 0bxx10'0000
						{
							if (m_sak != 0x20)
								return;
							
							MFRC522::ATS ats;
							if (p_pcd->PICC_RATS(&ats) != MFRC522::Status::OK)
								return;
							
							ats.Log();
							Time::sleep_for<Time::HighResClock>(ats.SFGT());
							
							const uint8_t ds = ats.DS(), dr = ats.DR();
							if (p_pcd->PICC_PPS(ds || dr ? std::make_optional(0) : std::nullopt) != MFRC522::Status::OK)
								return;
							
							Log::LOG_D("PPS");
							
							auto info = NXP_GET_VERSION_L4();
							if (!info)
							{
								if (m_sak != 0x20)
									return;
								
								// todo: historical bytes
								return;
							}
							
							Log::LOG_D("Version");
							
							switch (info->type)
							{
								case 0x01:
								case 0x81:
								{
									if (info->majorVersion == 0xA0)
									{
										if (info->type == 0x01)
										{
											switch (info->storageSize)
											{
												case 0x16:	m_type = Type::MF_DUOX_2K; break;
												case 0x18:	m_type = Type::MF_DUOX_4K; break;
												case 0x1A:	m_type = Type::MF_DUOX_8K; break;
												case 0x1C:	m_type = Type::MF_DUOX_16K; break;
											}
										}
										
										break;
									}
									else
									{
										switch (info->majorVersion & 0x0F)
										{
											case 0x1:
											{
												switch (info->storageSize)
												{
													case 0x10:	m_type = Type::MF_DF_EV1_256B; break;
													case 0x16:	m_type = Type::MF_DF_EV1_2K; break;
													case 0x18:	m_type = Type::MF_DF_EV1_4K; break;
													case 0x1A:	m_type = Type::MF_DF_EV1_8K; break;
												}
												
												break;
											}
											
											case 0x2:
											{
												switch (info->storageSize)
												{
													case 0x16:	m_type = Type::MF_DF_EV2_2K; break;
													case 0x18:	m_type = Type::MF_DF_EV2_4K; break;
													case 0x1A:	m_type = Type::MF_DF_EV2_8K; break;
													case 0x1C:	m_type = Type::MF_DF_EV2_16K; break;
													case 0x1E:	m_type = Type::MF_DF_EV2_32K; break;
												}
												
												break;
											}
											
											case 0x3:
											{
												switch (info->storageSize)
												{
													case 0x16:	m_type = Type::MF_DF_EV3_2K; break;
													case 0x18:	m_type = Type::MF_DF_EV3_4K; break;
													case 0x1A:	m_type = Type::MF_DF_EV3_8K; break;
												}
												
												break;
											}
										}
									}
									
									break;
								}
								
								case 0x02:
								case 0x82:
								{
									if (info->majorVersion == 0x11 && info->storageSize == 0x16)
										m_type = Type::MF_PL_EV1_2K_SL3;
									else if (info->majorVersion == 0x11 && info->storageSize == 0x18)
										m_type = Type::MF_PL_EV1_4K_SL3;
									else if (info->majorVersion == 0x22 && info->storageSize == 0x16)
										m_type = Type::MF_PL_EV2_2K_SL3;
									else if (info->majorVersion == 0x22 && info->storageSize == 0x18)
										m_type = Type::MF_PL_EV2_4K_SL3;
									
									break;
								}
								
								case 0x08:
								{
									m_type = Type::MF_DFL;
									break;
								}
								
								case 0x04:
								{
									if (info->majorVersion == 0xA0)
										m_type = Type::NTAG_X_DNA;
									else
										m_type = Type::NTAG4xx;
									
									break;
								}
							}
						}
						else						// 0bxx00'0000
						{
							if (m_sak != 0x00)
								return;
							
							if (auto info = NXP_GET_VERSION_L3())
							{
								switch (info->type)
								{
									case 0x03:
									{
										switch (info->majorVersion)
										{
											case 0x01:	m_type = Type::MF_UL_EV1; break;
											case 0x04:	m_type = Type::MF_UL_AES; break;
										}
										
										break;
									}
									
									case 0x04:
									{
										switch (info->subType)
										{
											case 0x02:
											{
												switch (info->storageSize)
												{
													case 0x0F:	m_type = Type::NTAG213; break;
													case 0x11:	m_type = Type::NTAG215; break;
													case 0x13:	m_type = Type::NTAG216; break;
													default:	m_type = Type::NTAG2xx;
												}
												
												break;
											}
											
											case 0x05:	m_type = Type::NTAG_I2C_PL; break;
											
											default:	m_type = Type::NTAG2xx;
										}
										
										break;
									}
								}
							}
							else
								;	// todo: Auth L3
						}
					}
				}
			}
		}
		
		MFClassic asClassic();
	};
	
	
	
	/**
	* MIFARE Classic access bits
	* @param	n							Three access bits: 0b(C2)(C1)(C0)
	* @retval	0b000(C2)'000(C1)'000(C0)	C2 = (@p n & 0b100) >> 2, C1 = (@p n & 0b010) >> 1, C0 = @p n & 0b001
	*/
	constexpr uint16_t operator""_mfca(unsigned long long n) noexcept { return (n & 0b001) | ((n & 0b010) << 3) | ((n & 0b100) << 6); }
	
	/// Handles MIFARE Classic EV1 1K/4K commands
	class MFClassic
	{
		friend class STM32T::RFID::PICC;
		
		PICC *p_picc;
		uint8_t m_authSector = 0xFF;
		
		MFClassic(PICC *picc) : p_picc(picc) {}
		
	public:
		static constexpr size_t KEY_SIZE = 6;		///< Size of the keys (A or B)
		
		using key_t = std::span<const uint8_t, KEY_SIZE>;
		
		/// The default key used for authentication if a key isn't provided.
		static constexpr std::array<const uint8_t, KEY_SIZE> DEFAULT_KEY = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
		
		/// Represents an authenticated sector
		class Sector
		{
		public:
			static constexpr size_t BLOCK_SIZE = 16;	///< Size of each memory block
			
			using block_read_t = std::span<uint8_t, BLOCK_SIZE + 2>;
			using block_write_t = std::span<const uint8_t, BLOCK_SIZE>;
			
		private:
			friend class STM32T::RFID::MFClassic;
			
			static constexpr uint8_t ACK = 0x0A;
			
			MFClassic *const cp_mfc;
			SharedArray<uint32_t> m_bits = {.val = 0x00FF'F000};	///< Nibbles: D1, D0, C3, C2, C1, C3n, C2n, C1n
			const uint8_t c_base;
			const bool c_isKeyB;
			
			/**
			* Access bits for a block
			* @param	b					[0:3] even for big sectors
			* @retval	0b000x'000y'000z	x = C3, y = C2, z = C1
			*/
			[[gnu::pure]] constexpr uint16_t C(uint8_t b) const { return m_bits.val >> (b + 12) & 0b111_mfca; }
			
			constexpr bool validate() const { return (~m_bits.val & 0xFFFu) == (m_bits.val >> 12 & 0xFFFu); }
			
			/**
			* @param	data	Must be at least 4 bytes long.
			*/
			Sector(MFClassic *mfc, uint8_t base, bool keyB) : cp_mfc(mfc), c_base(base), c_isKeyB(keyB) {}
			
			void Refresh(const uint8_t *buf) { std::memcpy(m_bits.arr, buf + KEY_SIZE, sizeof(m_bits)); }
			
			/// Write, Increment, Decrement, Restore
			template <bool W>
			bool WIDR(uint8_t command, uint8_t block, std::span<const uint8_t, W ? BLOCK_SIZE : 4> data)
			{
				if (block >= BlockCount())
					return false;
				
				uint8_t cmd[18] = { command, uint8_t(c_base + block) }, len = 1, validBits = 0;
				
				auto stat = cp_mfc->p_picc->p_pcd->Transceive({cmd, 4u}, true, cmd, &len, false, &validBits, 0, 6);	// 5.059 ms
				if (stat != PCD::Status::OK || len != 1 || validBits != 4 || (cmd[0] & 0x0F) != ACK)
					return false;
				
				std::memcpy(cmd, data.data(), data.size());
				validBits = 0;
				stat = cp_mfc->p_picc->p_pcd->Transceive({cmd, data.size() + 2u}, true, cmd, &len, false, &validBits, 0, W ? 11 : 6);	// 10.059/5.059 ms
				
				if constexpr (!W)
				{
					if (stat != PCD::Status::TIMEOUT)
					return false;
				}
				else if (stat != PCD::Status::OK || len != 1 || validBits != 4 || (cmd[0] & 0x0F) != ACK)
					return false;
				
				return true;
			}
			
		public:
			/// Reads the sector trailer block and updates access conditions.
			bool Refresh()
			{
				uint8_t buf[BLOCK_SIZE + 2];
				return Read(BlockCount() - 1, buf);
			}
			
			/**
			* Writes to the sector trailer block and updates the keys and the access conditions on the PICC.
			* The ModifyC() function doesn't take effect until this function is called.
			* @note If any key isn't provided, the DEFAULT_KEY is used.
			*/
			bool Update(key_t keyA = DEFAULT_KEY, key_t keyB = DEFAULT_KEY)
			{
				uint8_t buf[BLOCK_SIZE];
				
				std::memcpy(buf, keyA.data(), keyA.size());
				std::memcpy(buf + keyA.size(), m_bits.arr, 4);
				std::memcpy(buf + keyA.size() + 4, keyB.data(), keyB.size());
				
				return Write(BlockCount() - 1, buf);
			}
			
			/**
			* Modifies the access condition for a block or blocks. You can call this function to modify the access bits for multiple blocks
			* and then persist the changes via a call to Update().
			* @param	b		[0:3] or [0:15]: The block number in the sector
			* @param	c		The access bits for the block in the format provided by the STM32T::RFID::operator""_mfca.
			*/
			bool ModifyC(uint8_t b, uint16_t c)
			{
				if (b >= BlockCount())
					return false;
				
				if (c_base >= 128)
					b /= 5;
				
				const uint32_t mask = (0b111_mfca << 12 | 0b111_mfca) << b, val = (c << 12 | (~c & 0x0FFF)) << b;
				m_bits.val = (val & mask) | (m_bits.val & ~mask);
				
				return true;
			}
			
			constexpr bool canReadA() const { return canReadA(c_isKeyB); }
			constexpr bool canWriteA() const { return canWriteA(c_isKeyB); }
			constexpr bool canReadB() const { return canReadB(c_isKeyB); }
			constexpr bool canWriteB() const { return canWriteB(c_isKeyB); }
			constexpr bool canWriteAB() const { return canWriteAB(c_isKeyB); }
			constexpr bool canReadAccessBits() const { return canReadAccessBits(c_isKeyB); }
			
			constexpr bool canWriteAccessBits() const { return canWriteAccessBits(c_isKeyB); }
			
			/**
			* @param	b				[0:2] or [0:14]: The block number in the sector
			* @note For sectors with more than 4 blocks, the access conditions are the same for groups of 5 blocks (0:4, 5:9, 10:14).
			*/
			constexpr bool canReadBlock(uint8_t b) const { return canReadBlock(b, c_isKeyB); }
			
			/**
			* @copydetails canWriteBlock
			* @note The first block of the first sector is always read-only.
			*/
			constexpr bool canWriteBlock(uint8_t b) const { return canWriteBlock(b, c_isKeyB); }
			
			/// @copydetails canWriteBlock
			constexpr bool canIncBlock(uint8_t b) const { return canIncBlock(b, c_isKeyB); }
			
			/**
			* Decrement, Transfer, Restore
			* @copydetails canWriteBlock
			*/
			constexpr bool canDTRBlock(uint8_t b) const { return canDTRBlock(b, c_isKeyB); }
			
			
			
			/**
			* @copybrief canReadA
			* @copydetails canReadA
			*/
			constexpr bool canReadA(bool keyB) const { return false; }
			
			/**
			* @copybrief canWriteA
			* @copydetails canWriteA
			*/
			constexpr bool canWriteA(bool keyB) const
			{
				if (!keyB)
					return (C(3) & 0b011_mfca) == 0b000_mfca;
				else
					return C(3) == 0b001_mfca || C(3) == 0b110_mfca;
			}
			
			/**
			* @copybrief canReadB
			* @copydetails canReadB
			*/
			constexpr bool canReadB(bool keyB) const
			{
				if (!keyB)
					return C(3) == 0b000_mfca || C(3) == 0b010_mfca || C(3) == 0b100_mfca;
				else
					return false;
			}
			
			/**
			* @copybrief canWriteB
			* @copydetails canWriteB
			*/
			constexpr bool canWriteB(bool keyB) const { return canWriteA(keyB); }
			
			/**
			* @copybrief canWriteAB
			* @copydetails canWriteAB
			*/
			constexpr bool canWriteAB(bool keyB) const { return canWriteA(keyB); }
			
			/**
			* @copybrief canReadAccessBits
			* @copydetails canReadAccessBits
			*/
			constexpr bool canReadAccessBits(bool keyB) const
			{
				if (!keyB)
					return true;
				else
					return !canReadB(false);
			}
			
			/**
			* @copybrief canWriteAccessBits
			* @copydetails canWriteAccessBits
			*/
			constexpr bool canWriteAccessBits(bool keyB) const
			{
				if (!keyB)
					return C(3) == 0b100_mfca;
				else
					return C(3) == 0b110_mfca || C(3) == 0b101_mfca;
			}
			
			/**
			* @copybrief canReadBlock
			* @copydetails canReadBlock
			*/
			constexpr bool canReadBlock(uint8_t b, bool keyB) const
			{
				if (c_base >= 128)
					b /= 5;
				
				if (b > 2 || C(b) == 0b111_mfca)
					return false;
				
				if (!keyB)
					return C(b) != 0b110_mfca && C(b) != 0b101_mfca;
				else
					return !canReadB(false);
			}
			
			/**
			* @copybrief canWriteBlock
			* @copydetails canWriteBlock
			*/
			constexpr bool canWriteBlock(uint8_t b, bool keyB) const
			{
				if (c_base >= 128)
					b /= 5;
				
				if (b > 2)
					return false;
				
				if (!keyB)
					return C(b) == 0b000_mfca;
				else
					return !canReadB(false) && (C(b) == 0b000_mfca || C(b) == 0b001_mfca || C(b) == 0b011_mfca || C(b) == 0b110_mfca);
			}
			
			/**
			* @copybrief canIncBlock
			* @copydetails canIncBlock
			*/
			constexpr bool canIncBlock(uint8_t b, bool keyB) const
			{
				if (c_base >= 128)
					b /= 5;
				
				if (b > 2 || (c_base == 0 && b == 0))
					return false;
				
				if (!keyB)
					return C(b) == 0b000_mfca;
				else
					return !canReadB(false) && (C(b) == 0b000_mfca || C(b) == 0b011_mfca);
			}
			
			/**
			* @copybrief canDTRBlock
			* @copydetails canDTRBlock
			*/
			constexpr bool canDTRBlock(uint8_t b, bool keyB) const
			{
				if (c_base >= 128)
					b /= 5;
				
				if (b > 2)
					return false;
				
				return !canReadB(false) && (C(b) == 0b000_mfca || C(b) == 0b011_mfca || C(b) == 0b100_mfca);
			}
			
			
			
			/// @returns The number of block in the sector.
			[[gnu::pure]] constexpr uint8_t BlockCount() const { return c_base < 128 ? 4 : 16; }
			
			/// @returns The absolute address of the first block in the sector
			[[gnu::pure]] constexpr uint8_t FirstBlock() const { return c_base; }
			
			/**
			* @param		block		The block number [0:3] or [0:15]
			* @param[out]	data		Must be at least `BLOCK_SIZE + 2` bytes long. The first `BLOCK_SIZE` bytes will be the block data.
			* @note @p data will always be modified, even if the return value is @c false .
			* @note Autoamtically refreshes the access conditions if the block being read is the sector trailer.
			*/
			bool Read(uint8_t block, block_read_t data)
			{
				if (block >= BlockCount())
					return false;
				
				data[0] = 0x30;
				data[1] = c_base + block;
				
				uint8_t len = data.size();
				const auto stat = cp_mfc->p_picc->p_pcd->Transceive(data.first(4), true, data.data(), &len, true, nullptr, 0, 7);	// 6.548 ms
				
				if (stat == PCD::Status::OK && len == data.size())
				{
					if (block == BlockCount() - 1)
						Refresh(data.data());
					
					return true;
				}
				
				return false;
			}
			
			/**
			* @param		block		The block number [0:3] or [0:15]
			* @param		data		Must be at least 16 bytes long.
			* @attention Be carefrul when writing to the sector trailer block (`BlockCount() - 1`) as writing an invalid value will block the whole sector.
			*/
			bool Write(uint8_t block, block_write_t data) { return WIDR<true>(0xA0, block, data); }
			
			/**
			* Creates a value block\. Overwrites any existing value.
			* @param		block		The block number [0:2] or [0:14]
			* @param		val			The value to write
			* @param		addr		The address to put in the value block (`FirstBlock() + @p block` by default)
			* @note The Transfer() command can also be used to create a value block by copying another value block.
			*/
			bool SetValue(uint8_t block, int32_t val = 0, std::optional<uint8_t> addr = std::nullopt)
			{
				if (block >= BlockCount() - 1)
					return false;
				
				uint8_t data[16];
				unpack_le<int32_t>(data, val);
				
				data[8] = data[0];
				data[9] = data[1];
				data[10] = data[2];
				data[11] = data[3];
				
				data[4] = ~data[0];
				data[5] = ~data[1];
				data[6] = ~data[2];
				data[7] = ~data[3];
				
				if (!addr)
					addr = c_base + block;
				
				data[12] = data[14] = *addr;
				data[13] = data[15] = ~data[12];
				
				return Write(block, data);
			}
			
			/**
			* Checks if a block is a value block and returns the stored value.
			* @param		block		The block number [0:2] or [0:14]
			* @param		data		The contents of the block. If not provided, it will be read from the PICC.
			* @retval		val,addr	A pair of the stored value and stored address
			*/
			constexpr std::optional<std::pair<int32_t, uint8_t>> GetValue(uint8_t block, std::optional<block_write_t> data = std::nullopt)
			{
				if (block >= BlockCount() - 1)
					return std::nullopt;
				
				uint8_t _b[BLOCK_SIZE + 2];
				const uint8_t *buf = _b;
				
				if (!data)
				{
					if (!Read(block, _b))
						return std::nullopt;
				}
				else
					buf = data->data();
				
				const int32_t val = pack_le<int32_t>(buf);
				
				if (pack_le<int32_t>(buf + 8) == val
					&& pack_le<int32_t>(buf + 4) == ~val
					&& buf[12] == buf[14] && buf[13] == buf[15] && uint8_t(~buf[13]) == buf[12])
					return std::make_pair(val, buf[12]);
				
				return std::nullopt;
			}
			
			/**
			* @param		block		The block number [0:2] or [0:14]
			* @param		inc			The value to add to the stored value
			*/
			bool Increment(uint8_t block, int32_t inc)
			{
				return WIDR<false>(0xC1, block, std::span<const uint8_t, 4>{reinterpret_cast<const uint8_t *>(&inc), 4u});
			}
			
			/**
			* @param		block		The block number [0:2] or [0:14]
			* @param		dec			The value to subtract from the stored value
			*/
			bool Decrement(uint8_t block, int32_t dec)
			{
				return WIDR<false>(0xC0, block, std::span<const uint8_t, 4>{reinterpret_cast<const uint8_t *>(&dec), 4u});
			}
			
			/**
			* @param		block		The block number [0:2] or [0:14]
			* @param		dec			The value to subtract from the stored value
			*/
			bool Restore(uint8_t block)
			{
				uint8_t _buf[4];
				return WIDR<false>(0xC2, block, _buf);
			}
			
			bool Transfer(uint8_t block)
			{
				if (block >= BlockCount())
					return false;
				
				uint8_t cmd[4] = { 0xB0, uint8_t(c_base + block) }, len = 1, validBits = 0;
				
				auto stat = cp_mfc->p_picc->p_pcd->Transceive(cmd, true, cmd, &len, false, &validBits, 0, 11);	// 10.059 ms
				if (stat != PCD::Status::OK || len != 1 || validBits != 4 || (cmd[0] & 0x0F) != ACK)
					return false;
				
				return true;
			}
		};
		
		friend class STM32T::RFID::MFClassic::Sector;
		
		~MFClassic() {}
		
		[[gnu::pure]] constexpr size_t BlockCount() const
		{
			switch (p_picc->m_type)
			{
				case PICC::Type::MF_MINI:	return 5 * 4;
				case PICC::Type::MF_CL_1K:	return 16 * 4;
				case PICC::Type::MF_CL_4K:	return 32 * 4 + 8 * 16;
				default:					return 0;
			}
		}
		
		[[gnu::pure]] constexpr uint8_t SectorCount() const
		{
			switch (p_picc->m_type)
			{
				case PICC::Type::MF_MINI:	return 5;
				case PICC::Type::MF_CL_1K:	return 16;
				case PICC::Type::MF_CL_4K:	return 32 + 8;
				default:					return 0;
			}
		}
		
		/// @returns The number of blocks in the sector;
		[[gnu::pure]] constexpr uint8_t SectorBlockCount(uint8_t sector) const
		{
			switch (p_picc->m_type)
			{
				case PICC::Type::MF_MINI:	return sector < 5 ? 4 : 0;
				case PICC::Type::MF_CL_1K:	return sector < 16 ? 4 : 0;
				case PICC::Type::MF_CL_4K:	return sector < 32 ? 4 : (sector < 40 ? 16 : 0);
				default:					return 0;
			}
		}
		
		/// @returns The block number (address) of the first block in the sector.
		[[gnu::pure]] constexpr uint8_t SectorBlockNumber(uint8_t sector) const
		{
			switch (p_picc->m_type)
			{
				case PICC::Type::MF_MINI:	return sector < 5 ? sector * 4 : 0;
				case PICC::Type::MF_CL_1K:	return sector < 16 ? sector * 4 : 0;
				case PICC::Type::MF_CL_4K:	return sector < 32 ? sector * 4 : (sector < 40 ? 128 + (sector - 32) * 16 : 0);
				default:					return 0;
			}
		}
		
		/// @returns The sector number for the provided block address.
		[[gnu::pure]] constexpr uint8_t BlockSectorNumber(uint8_t block) const
		{
			switch (p_picc->m_type)
			{
				case PICC::Type::MF_MINI:	return block < BlockCount() ? block / SectorBlockCount(0) : 0;
				case PICC::Type::MF_CL_1K:	return block < BlockCount() ? block / SectorBlockCount(0) : 0;
				case PICC::Type::MF_CL_4K:	return block < 32 * 4 ? block / SectorBlockCount(0) : block / SectorBlockCount(32);
				default:					return 0;
			}
		}
		
		/// @returns The relative block number of the block in its respective sector.
		[[gnu::pure]] constexpr uint8_t BlockNumToSectBlockNum(uint8_t block) { return block - SectorBlockNumber(BlockSectorNumber(block)); }
		
		/**
		* Authenticates the sector that contains @p blockAddr.
		* @param	key				The key used for authentication
		* @param	isKeyB			If @c true, @p key is considered to be key B, otherwise key A.
		* @param	autoRefresh		If @c true, attempts refreshing the sector after authentication.
		* @note The returned object becomes invalid if another sector is authenticated.
		*/
		std::optional<Sector> AuthenticateBlock(uint8_t blockAddr, key_t key, bool isKeyB, bool autoRefresh)
		{
			if (!p_picc->m_selected)
			{
				if (p_picc->Select())
					m_authSector = 0xFF;
				else
					return std::nullopt;
			}
			
			if (blockAddr >= BlockCount())
				return std::nullopt;
			
			const uint8_t sector = BlockSectorNumber(blockAddr);
			
			if (m_authSector != sector)
			{
				if (p_picc->p_pcd->Classic_Authenticate(isKeyB, blockAddr, key.data(), p_picc->m_id + p_picc->m_idLen - 4) == PCD::Status::OK)
					m_authSector = sector;
				else
				{
					//m_authSector = 0xFF;
					return std::nullopt;
				}
			}
			
			Sector s = Sector(this, SectorBlockNumber(sector), isKeyB);
			if (autoRefresh && !s.Refresh())
				return std::nullopt;
			
			return std::move(s);
		}
		
		/// Authenticates a sector.
		/// @copydetails AuthenticateBlock
		std::optional<Sector> AuthenticateSector(uint8_t sector, key_t key, bool isKeyB, bool autoRefresh)
		{
			if (!p_picc->m_selected)
			{
				if (p_picc->Select())
					m_authSector = 0xFF;
				else
					return std::nullopt;
			}
			
			if (sector >= SectorCount())
				return std::nullopt;
			
			if (m_authSector != sector)
			{
				if (p_picc->p_pcd->Classic_Authenticate(isKeyB, SectorBlockNumber(sector), key.data(), p_picc->m_id + p_picc->m_idLen - 4) == PCD::Status::OK)
					m_authSector = sector;
				else
				{
					//m_authSector = 0xFF;
					return std::nullopt;
				}
			}
			
			Sector s = Sector(this, SectorBlockNumber(sector), isKeyB);
			if (autoRefresh && !s.Refresh())
				return std::nullopt;
			
			return std::move(s);
		}
		
		/**
		* Copies the contents of the PICC to a buffer. The buffer can later be used to copy the contents to another PICC.
		* For now, only uses one key to read all blocks.
		* @param	buf				The buffer to copy to
		* @param	keyA			The value of key A that will be copied into the buffer in its appropriate location
		* @param	key				The key used for authentication
		* @param	isKeyB			If @c true, @p key is considered to be key B, otherwise key A.
		* @attention @p buf must be at least {BlockCount() * Sector::BLOCK_SIZE + 2} bytes long.
		* @note The buffer might get modified even if the copy fails.
		* @returns @c true if all blocks including sector trailers were read and copied successfully.
		*/
		bool CopyToBuffer(std::span<uint8_t> buf, key_t keyA, key_t key, bool isKeyB)
		{
			if (buf.size() < BlockCount() * Sector::BLOCK_SIZE + 2)
				return false;
			
			for (uint8_t s = 0; s < SectorCount(); ++s)
			{
				auto sector = AuthenticateSector(s, key, isKeyB, false);
				if (!sector)
					return false;
				
				uint8_t b = 0;
				for (; b < sector->BlockCount(); ++b)
				{
					if (!sector->Read(b,
						std::span<uint8_t, Sector::BLOCK_SIZE + 2>(buf.subspan((sector->FirstBlock() + b) * Sector::BLOCK_SIZE, Sector::BLOCK_SIZE + 2))))
						return false;
				}
				
				// Check access conditions after they've been refreshed by reading the sector trailer.
				if (!sector->canReadAccessBits() || !sector->canReadB())
					return false;
				
				--b;
				std::memcpy(&buf[(sector->FirstBlock() + b) * Sector::BLOCK_SIZE], keyA.data(), keyA.size());	// copy key A
			}
			
			return true;
		}
		
		/**
		* Copies the contents of the buffer to the PICC.
		* For now, only uses one key to write to all blocks.
		* @note This operation might modify the keys for all blocks.
		* @param	buf				The buffer to copy from
		* @param	key				The key used for authentication
		* @param	isKeyB			If @c true, @p key is considered to be key B, otherwise key A.
		* @attention @p buf must be at least {BlockCount() * Sector::BLOCK_SIZE} bytes long.
		* @note The first block is read-only and won't be modified.
		*/
		bool CopyFromBuffer(std::span<const uint8_t> buf, key_t key, bool isKeyB)
		{
			if (buf.size() < BlockCount() * Sector::BLOCK_SIZE)
				return false;
			
			for (int8_t s = SectorCount() - 1; s >= 0; --s)
			{
				auto sector = AuthenticateSector(s, key, isKeyB, true);
				if (!sector || !sector->canWriteAB() || !sector->canWriteAccessBits())
					return false;
				
				for (uint8_t b = s == 0; b < sector->BlockCount() - 1; ++b)
					if (!sector->canWriteBlock(b))
						return false;
			}
			
			for (uint8_t s = 0; s < SectorCount(); ++s)
			{
				auto sector = AuthenticateSector(s, key, isKeyB, false);
				if (!sector)
					return false;
				
				for (uint8_t b = s == 0; b < sector->BlockCount(); ++b)
				{
					if (!sector->Write(b,
						std::span<const uint8_t, Sector::BLOCK_SIZE>(buf.subspan((sector->FirstBlock() + b) * Sector::BLOCK_SIZE, Sector::BLOCK_SIZE))))
						return false;
				}
			}
			
			return true;
			
			
			
			for (size_t b = 1; b < BlockCount(); ++b)
			{
				auto sector = AuthenticateBlock(b, key, isKeyB, false);
				if (!sector
					|| !sector->Write(BlockNumToSectBlockNum(b),
						std::span<const uint8_t, Sector::BLOCK_SIZE>(buf.subspan(b * Sector::BLOCK_SIZE, Sector::BLOCK_SIZE))))
					return false;
			}
			
			return true;
		}
	};
}

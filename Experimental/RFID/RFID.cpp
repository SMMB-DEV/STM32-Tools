#include "./RFID.hpp"



namespace STM32T::RFID
{
	MFClassic PICC::asClassic()
	{
		return MFClassic(*this);
	}
}

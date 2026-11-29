#include "./RFID.hpp"



namespace STM32T::RFID
{
	std::optional<PICC> PCD::SelectPICC()
	{
		PICC picc(this);
		if (picc.Select())
			return std::move(picc);
		
		return std::nullopt;
	}
	
	MFClassic PICC::asClassic()
	{
		return MFClassic(this);
	}
}

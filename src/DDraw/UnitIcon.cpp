#include "oddraw.h"
#include "PCX.H"
#include "TAMem.h"
#include "UnitDrawer.h"
#include "hook/etc.h"

UnitIcon::UnitIcon (char * FileName)
{
	char FileName_var[0x100];
	
	strcpy_s ( FileName_var, FileName);
	_strlwr_s ( FileName_var, 0x100);
	
	pcx= NULL;

	int NameEnd= strlen ( FileName_var);

	if (0==strcmp ( &FileName_var[NameEnd- 3], "pcx"))
	{
		pcx= new PCX;
		if (!pcx->Load ( FileName_var))
		{
			delete pcx;
			pcx= NULL;
		}
	}
}
UnitIcon::~UnitIcon ()
{
	delete pcx;
	pcx= NULL;
}
LONG UnitIcon::Width ()
{
	return pcx ? pcx->Width() : 0;
}
LONG UnitIcon::Height ()
{
	return pcx ? pcx->Height() : 0;
}
LPBYTE UnitIcon::Data ()
{
	return pcx ? pcx->PCXData() : NULL;
}
long UnitIcon::BufSize ()
{
	return pcx ? pcx->BufSize() : 0;
}
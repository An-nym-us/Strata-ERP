// A library with two model classes that names their fields when asked, as an app's first record does. LetGo.cpp loads it and lets
// go of it, to see that what the classes made goes with it. Built a second time without them (FIXTURE_PLAIN), to compare.
#include <Strata/Model.h>

#ifndef FIXTURE_PLAIN
using namespace Strata;

struct FOne : TModel<FOne>
{
	STRATA_MODEL_CLASS(FOne)
	FChar Name = Char("name").Required();
	FInteger Quantity = Integer("quantity");
	FMany2one Other = Many2one("other_id", "fixture.one");
};
struct FMore : TExtend<FMore, FOne>
{
	STRATA_MODEL_CLASS(FMore)
	FFloat Price = Float("price");
};
#endif

STRATA_KEEPS

extern "C" STRATA_EXPORT int NameFields(const st_host_api* Api);
extern "C" STRATA_EXPORT int NameFields(const st_host_api* Api)
{
	Strata::GApi = Api;
#ifdef FIXTURE_PLAIN
	return 1;
#else
	const void* const One = &FOne::Prototype();
	const void* const More = &FMore::Prototype();
	return One != More ? 1 : 0;
#endif
}

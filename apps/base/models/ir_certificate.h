// The certificate a company gave on the Settings screen for encrypted connections (HTTPS), kept in the database so that
// every server of it shows the same one.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// Strata's own. At most one record: the server writes it, after its checks, when a Settings administrator gives a
	// certificate (src/server/ServerCertificate.cpp); nobody writes it from outside, so nothing unchecked reaches a server
	// at its next start. The key is sealed and never sent; the rest is what any browser is shown anyway.
	struct FIrCertificate : TModel<FIrCertificate>
	{
		STRATA_MODEL_CLASS(FIrCertificate)
		static constexpr auto _name = "ir.certificate";
		static constexpr auto _description = "Certificate";
		static constexpr auto _rec_name = "name";

		FChar Name = Char("name").String("Made for").Required();
		Strata::FText Names = Text("names").String("All names").Required();
		Strata::FText Certificate = Text("certificate").Required(); // PEM, with those it was signed by
		Strata::FText SealedKey = Text("sealed_key").Required().Copy(false).Secret();
		FChar Fingerprint = Char("fingerprint").String("Fingerprint (SHA-256)").Required();
		FChar Issuer = Char("issuer").String("Given out by");
		FDatetime EndsAt = Datetime("ends_at").String("Good until").Required();
	};

} // namespace Strata

// The file store in a bucket of an object store (Amazon S3, or another that speaks as it does), for several servers
// that share no folder.
#pragma once

#include "records/FilePlace.h"
#include "server/BucketRequest.h"

#include <memory>
#include <string>
#include <vector>

namespace Strata::Server
{

	// Files under the name `Own` in the bucket, reading also what is under the names `Before` and what is still in `Folder`,
	// where the files were until a bucket was chosen (or none): those are brought over one by one (TakeHome). What is deleted
	// goes from `Folder` too: one that may be another database's says by itself what may go (Core::OpenFolderStore).
	std::shared_ptr<Core::IFileStore> OpenBucketStore(const std::shared_ptr<const FBucket>& Bucket, const std::string& Own, const std::vector<std::string>& Before, const std::shared_ptr<Core::IFileStore>& Folder);
	// The store of the database the host serves, under a name of its own in the bucket, as OpenDatabaseFiles does in a
	// folder. `Folder`: where its files were kept before, or empty. They are copied from there, and deleted there only once it
	// is certain that the folder is this database's.
	std::shared_ptr<Core::IFileStore> OpenDatabaseBucket(const FBucketPlace& Place, const std::string& Folder);
	// What database.files_home says once all files of a database that was found to be a copy are under its own name `Own` in
	// the bucket: until then it still reads some under the name of the one it came from.
	std::string BucketHomeName(const std::string& Bucket, const std::string& Own);
	// The notes that say whose a name in the bucket is, and who reads there.
	std::shared_ptr<Core::IPlaceNotes> NotesInBucket(const std::shared_ptr<const FBucket>& Bucket);
	// Deletes everything under a database's name in the bucket, its mark last. Whoever asks for it has looked before that the
	// name is that database's (Core::WhyFilesStay).
	void DeleteDatabaseName(const FBucket& Bucket, const std::string& Own);

} // namespace Strata::Server

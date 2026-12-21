# vcs: version control (commits, proposals, permission rules, review, change sets, the history on disk)
affrescoui_module(vcs
	# revisions: the repository's commits, what a revision changes, and the size limits on it
	src/revisions/Repository.cpp
	src/revisions/Revisions.cpp
	src/revisions/RepositoryDocuments.cpp
	src/revisions/Deltas.cpp
	src/revisions/TreeHash.cpp
	src/revisions/Budget.cpp
	src/revisions/RepositoryAssets.cpp
	# history: the history on disk (snapshots, refs, packs) and loading it back, the log and change sets
	src/history/RepositoryHistory.cpp
	src/history/RepositoryChanges.cpp
	src/history/RepositoryUndo.cpp
	src/history/HistoryStore.cpp
	# review: proposals, the three-way merge and repairing change sets
	src/review/RepositoryReview.cpp
	src/review/RepositoryProposals.cpp
	src/review/Merge.cpp
	src/review/ChangeSetRepair.cpp
	# permissions: permission rules, data policies and roles
	src/permissions/Permissions.cpp
	src/permissions/Policy.cpp
	src/permissions/PolicyRepository.cpp
	src/permissions/Roles.cpp
	# peers: leases on parts of a screen and who is connected
	src/peers/Leases.cpp
	src/peers/LeasesRepository.cpp
	src/peers/Presence.cpp
	# runs: who may run a command (the rules), the runs that wait and the log, the run grants
	src/runs/RunRules.cpp
	src/runs/RunLog.cpp
	src/runs/RunGrants.cpp
	# layers: the history as a stack of layers, and the document a view of them gives (affresco/core/Layers.hpp)
	src/layers/LayerStack.cpp
	src/layers/RepositoryLayers.cpp
	src/layers/TakeOut.cpp
	# The revision a composition proof installs, shared with the features service and the command line
	src/CompositionProofRevision.cpp)
target_link_libraries(affrescoui_vcs PUBLIC affrescoui::core nlohmann_json::nlohmann_json)

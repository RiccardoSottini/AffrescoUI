;; data.lisp: the queries every server answers whoever keeps it, whatever its program says. None names anything of one
;; server: what its models, commands and rules are comes with the query `contract`.
{:connections {:server {:server "http://127.0.0.1:7420"
                        :contract "console.contract.lisp"
                        :note "The server on this machine, unless --server names another."}}
 :queries {:contract {:from server/contract :note "What the server offers whoever keeps it"}
           :records {:from server/records :with {:model ~(or-else state.model (first (keys data.contract.models))) :limit 200} :note "The model chosen"}
           :runs {:from server/runs :with {:limit 200} :note "Who ran what"}
           :traces {:from server/traces :with {:limit 200} :note "What each call did"}
           :trace {:from server/traces :with {:trace ~state.trace :limit 1} :note "The call chosen, in sentences"}
           :measurements {:from server/measurements :note "How each definition fares, this hour"}
           :logs {:from server/logs :with {:limit 200} :note "What was written down"}
           :proposals {:from server/proposals :note "The changes that wait"}
           :decisions {:from server/decisions :with {:limit 200} :note "Those that were decided"}
           :clients {:from server/clients :note "Who uses what"}
           :asks {:from server/asks :with {:limit 200} :note "What people asked for"}}}

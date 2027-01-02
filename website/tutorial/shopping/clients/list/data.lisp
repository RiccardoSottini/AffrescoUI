;; data.lisp: where the records come from. What may be asked and done is the contract's: nothing is described again.
{:connections {:home {:server "http://127.0.0.1:7420"
                      :contract "../../contract/member.contract.lisp"}}
 :queries {:items {:from home/toBuy}}}

let wallet;

const field = (id) => document.getElementById(id);

window.addEventListener('eip6963:announceProvider', ({ detail }) => {
  wallet = detail.provider;
  field('wallet').textContent = detail.info.name;
});
window.dispatchEvent(new Event('eip6963:requestProvider'));

// Shows the answer of the wallet: the value, or the code of the error.
const ask = (id, method, params) => wallet.request({ method, params }).then(
  (value) => { field(id).textContent = value; },
  (error) => { field(id).textContent = `error ${error.code}`; },
);

field('connect').onclick = () => ask('account', 'eth_requestAccounts');
field('sign').onclick = () => ask('signature', 'personal_sign', ['0x68656c6c6f', field('account').textContent]);

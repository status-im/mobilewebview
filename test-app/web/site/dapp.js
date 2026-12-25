let wallet;

const field = (id) => document.getElementById(id);
const hear = (accounts) => { field('changes').textContent += accounts; };

window.addEventListener('eip6963:announceProvider', ({ detail }) => {
  wallet = detail.provider;
  field('wallet').textContent = detail.info.name;
  // Listens twice and stops once, so it hears every change once.
  wallet.on('accountsChanged', hear).on('accountsChanged', hear).removeListener('accountsChanged', hear);
});
window.dispatchEvent(new Event('eip6963:requestProvider'));

// Shows the answer of the wallet: the value, or the code of the error.
const ask = (id, method, params) => {
  field(id).textContent = '';
  wallet.request({ method, params }).then(
    (value) => { field(id).textContent = String(value); },
    (error) => { field(id).textContent = `error ${error.code}`; },
  );
};

field('connect').onclick = () => ask('account', 'eth_requestAccounts');
field('sign').onclick = () => ask('signature', 'personal_sign', ['0x68656c6c6f', field('account').textContent]);
field('ask').onclick = () => {
  const { method, params } = JSON.parse(field('request').value);
  ask('answer', method, params);
};

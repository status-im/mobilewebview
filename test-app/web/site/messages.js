const transport = window.qt && window.qt.webChannelTransport;
if (transport) {
  transport.onmessage = (event) => {
    document.getElementById('received').textContent = event.data;
  };
  document.getElementById('send').onclick = () => {
    transport.send(document.getElementById('text').value);
  };
} else {
  document.getElementById('received').textContent = 'no bridge';
}

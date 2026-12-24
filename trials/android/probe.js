new QWebChannel(qt.webChannelTransport, (channel) => {
  document.documentElement.dataset.note = channel.objects.greeter.note;
});

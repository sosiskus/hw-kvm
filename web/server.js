const express = require('express');
const app = express();
const path = require('path');

var togled = false;

app.use(express.static('public'));

app.get('/', (req, res) => {
  res.sendFile(path.join(__dirname, 'public', 'index.html'));
});

app.get('/json-data', (req, res) => {
  res.json({
    'ip': [2, 0, 0, 2],
    'subnet': [255, 0, 0, 0],
    'mac': [0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF],
    'name': 'My Device',
    'startUni': 0,
    'maxUnis': 10,
    'dmxUniverse': 0,
    'inputColorOrder': 'RGB',
    'ledTypes': [
      { name: 'WS2812' },
      { name: 'WS2811' },
      { name: 'WS2813' }
    ],
    'selectedLedType': { name: 'WS2812' },
    'spiBrightness': 0.75,
    'maxCurrent': 2.89,
    'softwareVersion': '1.0.0',
    'logLevel': 1,
    'bitsPerColor': 12,
    'compacted': false,
    'universeSplit': false,
    'whiteGen': 1,
    'dmxBrightness': 0.9,
    'enableSpi': true,
    'enableDMX': false,
    'powerThroughPixeldriver': togled
  });
});

app.get('/sync-current', (req, res) => {
  // generate a random float number between -20 and 20
  // const random = Math.random() * 20;

  // generate random number from 0 to 10
  // const random2 = Math.floor(Math.random() * 11);
  const random = 1;
  const random2 = 1;
  if (random2 > 9) {
    res.json({
      'current': random,
      'ocpProtection': true
    });
  } else if (random2 > 8) {
    res.json({
      'current': random,
      'ocpProtection': false
    });
  } else {
    res.json({
      'current': random,
      'ocpProtection': false
    });
  }
});

app.get('/reset-pp', (req, res) => {
  console.log('OCP Reset!');
  res.sendStatus(200);
});

app.get('/restart', (req, res) => {
  res.sendStatus(200);
});

app.get('/output-submit', (req, res) => {
  // get the value of the 'dmx' query string
  const dmx = req.query;
  console.log("out", dmx);

  // get the value of the 'power-through-pixeldriver' query string
  const powerThroughPixeldriver = req.query['power-through-pixeldriver'];
  console.log("powerThroughPixeldriver:", powerThroughPixeldriver);
  togled = powerThroughPixeldriver === 'true' ? true : false;


  // redirect to the home page
  res.sendStatus(200);
});

app.get('/network-submit', (req, res) => {
  // get the value of the 'dmx' query string
  const dmx = req.query;
  console.log("Rec: ", dmx);
  // redirect to the home page
  // res.redirect('/');
  // res.send("Network Submitted!");
  // send only 200 code
  res.sendStatus(200);
});

app.get('/input-submit', (req, res) => {
  // get the value of the 'dmx' query string
  const dmx = req.query;
  console.log(dmx);
  // redirect to the home page
  res.sendStatus(200);
});

app.get('/log-level-submit', (req, res) => {
  // get the value of the 'log-level' query string
  const logLevel = req.query;
  console.log(logLevel);
  // redirect to the home page
  res.sendStatus(200);
});

app.get('/download-logs', (req, res) => {
  // send a file download
  res.sendFile(path.join(__dirname, 'test', 'test-logs.txt'));
});

app.get('/reset-logs', (req, res) => {
  // send a file download
  res.sendStatus(200);
});

app.get('/jwt-validate', (req, res) => {
  // show query string
  console.log(req.query);
  
  // if there is query parameter 'jwt'
  if (req.query.jwt) {
    // send success
    res.send('JWT validated!');
  } else {
    // send error
    res.send('Random jwt token bla blablaaksflkdfmklsdf');
  }
});

app.post('/upload-firmware', (req, res) => {

  //wait for 5 sec
  setTimeout(() => {
    // send success
    res.send('Firmware uploaded!');
  }, 5000);



  // // send error
  // res.status(500).send('Error uploading firmware!');

});

const PORT = process.env.PORT || 3000;
app.listen(PORT, () => {
  console.log(`Server is running on port ${PORT}`);
});
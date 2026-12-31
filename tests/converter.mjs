import assert from 'node:assert/strict';
import definition from '../integrations/sunrail.mjs';
const calls = [];
const device = {getEndpoint: id => ({
    bind: (c, target) => calls.push([id, c, target]),
    configureReporting: (c, attrs) => assert.deepEqual(attrs.map(a => a.attribute), ['dcVoltage','dcCurrent','dcPower']),
    read: (c, attrs) => assert.equal(attrs.length, 3),
})};
await definition.configure(device, 'coordinator');
assert.deepEqual(calls, [[1,'haElectricalMeasurement','coordinator'],[2,'haElectricalMeasurement','coordinator']]);
assert.equal(definition.toZigbee.length, 0);
assert.equal(definition.exposes.length, 6);
const read = (ID,data) => definition.fromZigbee[0].convert(null,{endpoint:{ID},data});
assert.deepEqual(read(1,{dcVoltage:3912,dcCurrent:-32768,dcPower:152}),{pv_voltage:39.12,pv_current:null,pv_power:152});
assert.deepEqual(read(2,{dcVoltage:1346,dcCurrent:97}),{charger_voltage:13.46,charger_current:9.7});
assert.equal(read(3,{dcPower:110}),undefined);
console.log('Zigbee2MQTT binding, conversion and invalid readings passed');

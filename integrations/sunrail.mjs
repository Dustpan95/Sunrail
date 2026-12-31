// Zigbee2MQTT external converter for Sunrail-DC. Only bind, read and report.
import {access, presets} from 'zigbee-herdsman-converters/lib/exposes';

const measurements = [
    ['dcVoltage', 'voltage', 'V', 100],
    ['dcCurrent', 'current', 'A', 10],
    ['dcPower', 'power', 'W', 1],
];
const channels = ['pv', 'charger'];
const cluster = 'haElectricalMeasurement';
export default {
    fingerprint: [{modelID: 'Sunrail-DC', manufacturerName: 'Sunrail'}],
    model: 'Sunrail-DC',
    vendor: 'Sunrail',
    description: 'Solar array and MPPT output measurements',
    exposes: channels.flatMap(source => measurements.map(([, key, unit]) =>
        presets.numeric(source + '_' + key, access.STATE).withUnit(unit))),
    fromZigbee: [{
        cluster, type: ['attributeReport', 'readResponse'],
        convert(_model, msg) {
            const source = channels[msg.endpoint.ID - 1];
            if (!source) return;
            const result = {};
            for (const [attribute, key, , divisor] of measurements) {
                const raw = msg.data[attribute];
                if (Number.isInteger(raw)) {
                    result[source + '_' + key] = raw === -32768 ? null : raw / divisor;
                }
            }
            return result;
        },
    }],
    toZigbee: [],
    async configure(device, coordinator) {
        for (const id of [1, 2]) {
            const ep = device.getEndpoint(id);
            await ep.bind(cluster, coordinator);
            await ep.configureReporting(cluster, measurements.map(([attribute]) => ({
                attribute, minimumReportInterval: 5, maximumReportInterval: 60, reportableChange: 1,
            })));
            await ep.read(cluster, measurements.map(([attr]) => attr));
        }
    },
};

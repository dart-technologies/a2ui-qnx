import art.dart.a2ui.model.A2uiComponent;
import art.dart.a2ui.model.ComponentType;
import art.dart.a2ui.policy.A2uiActionClass;
import art.dart.a2ui.policy.A2uiActionPolicy;
import art.dart.a2ui.policy.A2uiPruner;
import art.dart.a2ui.policy.A2uiRestrictionPolicy;
import art.dart.a2ui.policy.A2uiValueLimits;
import art.dart.a2ui.protocol.A2uiMessage;
import art.dart.a2ui.protocol.A2uiMessageProcessor;
import art.dart.a2ui.protocol.A2uiProtocolException;

import com.google.gson.Gson;
import com.google.gson.GsonBuilder;
import com.google.gson.Strictness;
import com.google.gson.stream.JsonReader;
import com.google.gson.stream.JsonToken;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.StringReader;
import java.math.BigDecimal;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

public final class AaosPolicyEval {
    private static final Gson JSON = new GsonBuilder().serializeNulls().disableHtmlEscaping().create();
    private static final Set<String> FIELDS = Set.of("op", "surfaceId", "version", "catalogId",
            "components", "dataModel", "root", "display", "action");

    private AaosPolicyEval() {}

    public static void main(String[] args) throws IOException {
        BufferedReader input = new BufferedReader(
                new InputStreamReader(System.in, StandardCharsets.UTF_8));
        for (String line; (line = input.readLine()) != null;) {
            Map<String, Object> verdict;
            try {
                Map<String, Object> envelope = object(parse(line));
                verdict = evaluate(object(parse(string(envelope.get("request")))),
                        envelope.get("reading"));
            } catch (A2uiProtocolException rejection) {
                verdict = Map.of("error", rejection.getCategory().name().toLowerCase(Locale.ROOT));
            } catch (IOException | IllegalArgumentException rejection) {
                verdict = Map.of("error", "malformed");
            }
            System.out.println(JSON.toJson(verdict));
            System.out.flush();
        }
    }

    private static Map<String, Object> evaluate(Map<String, Object> request, Object observation) {
        require(FIELDS.containsAll(request.keySet()));
        Map<String, Object> reading = observation == null ? Map.of() : object(observation);
        boolean trusted = observation != null;
        int mask = number(reading, "mask");
        String op = string(request.getOrDefault("op", "drive"));
        if (op.equals("invoke")) {
            A2uiActionClass cls = A2uiActionPolicy.classify(string(request.get("action")), null);
            return Map.of("class", cls, "decision", A2uiActionPolicy.decide(cls, mask, trusted));
        }
        require(op.equals("drive"));
        String version = string(request.getOrDefault("version", "1.0"));
        require(Set.of("1.0", "v0.9").contains(version));
        String surfaceId = string(request.getOrDefault("surfaceId", "s"));
        Object catalogId = request.getOrDefault("catalogId", "automotive");
        String catalog = catalogId == null ? null : string(catalogId);
        String root = string(request.get("root"));
        require(request.get("components") instanceof List<?>);
        List<Map<String, Object>> components = new ArrayList<>();
        for (Object component : (List<?>) request.get("components")) {
            components.add(object(component));
        }
        Map<String, Object> data = object(request.getOrDefault("dataModel", Map.of()));
        A2uiMessageProcessor processor =
                new A2uiMessageProcessor("automotive", Set.of("1.0", "v0.9"));
        if (version.equals("1.0")) {
            processor.process(A2uiMessage.createSurfaceV1(
                    surfaceId, catalog, components, data, Map.of(), false));
        } else {
            processor.process(A2uiMessage.createSurface(version, surfaceId, catalog));
            processor.process(A2uiMessage.updateComponents(version, surfaceId, components));
        }
        Set<ComponentType> allowed = trusted ? A2uiRestrictionPolicy.allowedComponents(mask)
                : A2uiRestrictionPolicy.failClosedComponents();
        A2uiValueLimits limits = trusted
                ? A2uiValueLimits.from(mask, number(reading, "maxString"),
                        number(reading, "maxItems"), number(reading, "maxDepth"))
                : A2uiValueLimits.failClosed();
        A2uiComponent pruned = A2uiPruner.prune(processor.getSurface(surfaceId).project(root), allowed);
        A2uiComponent visible = pruned == null ? null : A2uiPruner.applyLimits(pruned, limits);
        Map<String, Object> result = new LinkedHashMap<>();
        Map<String, Object> classes = new LinkedHashMap<>();
        Map<String, Object> decisions = new LinkedHashMap<>();
        result.put("projection", visible == null ? null : tree(visible, mask, trusted, classes, decisions));
        result.put("classes", classes);
        result.put("decisions", decisions);
        return result;
    }

    private static Map<String, Object> tree(A2uiComponent node, int mask, boolean trusted,
            Map<String, Object> classes, Map<String, Object> decisions) {
        Map<String, Object> projected = new LinkedHashMap<>();
        projected.put("id", node.getId());
        projected.put("type", node.getType().catalogName());
        put(projected, "title", node.getTitle());
        put(projected, "subtitle", node.getSubtitle());
        put(projected, "action", node.getAction());
        put(projected, "actionClass", node.getActionClass());
        put(projected, "voicePhrase", node.getDeclaredVoicePhrase());
        if (node.isInteractive()) {
            A2uiActionClass cls = A2uiActionPolicy.classify(node.getAction(), node.getActionClass());
            classes.put(node.getId(), cls);
            decisions.put(node.getId(), A2uiActionPolicy.decide(cls, mask, trusted));
        }
        projected.put("children", node.getChildren().stream()
                .map(child -> tree(child, mask, trusted, classes, decisions)).toList());
        return projected;
    }

    private static void put(Map<String, Object> map, String key, Object value) {
        if (value != null) map.put(key, value);
    }

    private static void require(boolean valid) {
        if (!valid) throw new IllegalArgumentException("malformed adapter request");
    }

    @SuppressWarnings("unchecked")
    private static Map<String, Object> object(Object value) {
        require(value instanceof Map<?, ?>);
        return (Map<String, Object>) value;
    }

    private static String string(Object value) {
        require(value instanceof String);
        return (String) value;
    }

    private static int number(Map<String, Object> fields, String key) {
        Object value = fields.get(key);
        if (value == null) return 0;
        require(value instanceof BigDecimal);
        try {
            return ((BigDecimal) value).intValueExact();
        } catch (ArithmeticException outOfRange) {
            throw new IllegalArgumentException("expected an int32", outOfRange);
        }
    }

    private static Object parse(String source) throws IOException {
        try (JsonReader reader = new JsonReader(new StringReader(source))) {
            reader.setStrictness(Strictness.STRICT);
            Object value = value(reader, 0);
            require(reader.peek() == JsonToken.END_DOCUMENT);
            return value;
        }
    }

    private static Object value(JsonReader reader, int depth) throws IOException {
        require(depth < 128);
        return switch (reader.peek()) {
            case BEGIN_OBJECT -> {
                Map<String, Object> map = new LinkedHashMap<>();
                reader.beginObject();
                while (reader.hasNext()) {
                    String key = reader.nextName();
                    require(!map.containsKey(key));
                    map.put(key, value(reader, depth + 1));
                }
                reader.endObject();
                yield map;
            }
            case BEGIN_ARRAY -> {
                List<Object> list = new ArrayList<>();
                reader.beginArray();
                while (reader.hasNext()) list.add(value(reader, depth + 1));
                reader.endArray();
                yield list;
            }
            case STRING -> reader.nextString();
            case NUMBER -> new BigDecimal(reader.nextString());
            case BOOLEAN -> reader.nextBoolean();
            case NULL -> {
                reader.nextNull();
                yield null;
            }
            default -> throw new IllegalArgumentException("invalid JSON value");
        };
    }
}

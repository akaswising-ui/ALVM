room NativeModules {
    public static void main() {
        AL.print(AL.Core.version());
        AL.Core.assert(true, "core assert should pass");
        AL.print(AL.Core.toString(42));

        AL.print(AL.Math.clamp(14, 0, 10));
        AL.print(AL.Math.sign(-9));
        AL.print(AL.Math.sin(0.0));
        AL.print(AL.Math.radians(180.0) > 3.14);

        AL.print(AL.String.trim("   ALVM  "));
        AL.print(AL.String.indexOf("ALVM Studio", "VM"));
        AL.print(AL.String.lastIndexOf("ALVM Studio AL", "AL"));
        AL.print(AL.String.repeat("AL", 3));
        AL.print(AL.String.isEmpty(""));

        int[] values = [4, 5, 6];
        values = AL.Collections.append(values, 7);
        AL.print(AL.Collections.size(values));
        AL.print(AL.Collections.contains(values, 6));
        AL.Collections.set(values, 1, 9);
        AL.print(values[1]);
        values = AL.Collections.removeAt(values, 0);
        AL.print(values.length);
        values = AL.Collections.copy(values);
        values = AL.Collections.clear(values);
        AL.print(values.length);

        AL.print(AL.Files.writeText("module-tests/demo.txt", "hello"));
        AL.print(AL.Files.appendText("module-tests/demo.txt", "-alvm"));
        AL.print(AL.Files.readText("module-tests/demo.txt"));
        AL.print(AL.Files.size("module-tests/demo.txt"));
        AL.print(AL.Files.exists("module-tests/demo.txt"));
        AL.print(AL.Files.delete("module-tests/demo.txt"));

        AL.print(AL.Database.put("native-tests", "greeting", "hello-db"));
        AL.print(AL.Database.get("native-tests", "greeting", "missing"));
        AL.print(AL.Database.contains("native-tests", "greeting"));
        AL.print(AL.Database.remove("native-tests", "greeting"));
        AL.print(AL.Database.contains("native-tests", "greeting"));

        AL.print(AL.System.platform());
        AL.print(AL.System.randomInt(5, 5));
        AL.print(AL.System.uptimeMillis() >= 0);
        AL.print(AL.String.isEmpty(AL.Network.resolve("localhost")));
        AL.print(AL.Audio.isSupported());

        AL.UI.screen("AL Native Modules");
        AL.UI.text("status", "Ready");
        AL.Graphics.rect("box", 10, 20, 30, 40, 4294901760);
        AL.Game.game("AL Native Game");
        AL.Game.touchArea("touch", 0, 0, 100, 100, "onTouch");
    }

    public static void onTouch(string area) {
        AL.UI.setText("status", area);
    }
}
